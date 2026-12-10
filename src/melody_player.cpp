#include "melody_player.h"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <ArduinoJson.h>
#include "melody_assets/MelodyList.h"
#include "config.h"
#include "alarm_manager.h"

// Stesso canale LEDC di sound_effects.h (buzzer condiviso), senza includere
// l'header per non duplicare i suoi array PROGMEM in questa translation unit
#define _FX_LEDC_CHANNEL 5

static QueueHandle_t  _melodyQueue  = nullptr;
static volatile bool  _melodyActive = false;   // true mentre suona
static volatile bool  _melodyAbort  = false;   // settabile da qualsiasi core per fermare

static volatile uint32_t _melodyDoneSeq = 0;               // seq dell'ultima richiesta terminata
static volatile uint8_t  _melodyEndReason = MELODY_END_NONE;

// ---- Pulsanti letti dal task durante una sveglia ----
// Il loop principale puo' restare bloccato (scroll, HTTPS): il task risponde comunque.
static uint8_t  _btnMode = MELODY_BTN_MAINLOOP;
static bool     _btnRaw = false;
static bool     _btnStable = false;
static uint32_t _btnChangeAt = 0;
static uint32_t _btnDownAt = 0;
static bool     _btnArmed = false;       // pressione iniziata durante questa riproduzione
#define BTN_DEBOUNCE_MS 30

static bool anyButtonPressed() {
#if BUTTON_LOGIC_INVERTED == 1
    return !digitalRead(BUTTON_MODE) || !digitalRead(BUTTON_SEC);
#else
    return digitalRead(BUTTON_MODE) || digitalRead(BUTTON_SEC);
#endif
}

static void buttonPollReset() {
    _btnRaw = _btnStable = anyButtonPressed();  // ignora una pressione gia' in corso
    _btnChangeAt = millis();
    _btnArmed = false;
}

static void buttonPoll() {
    if (_btnMode == MELODY_BTN_MAINLOOP || _melodyAbort) return;
    bool raw = anyButtonPressed();
    uint32_t now = millis();
    if (raw != _btnRaw) { _btnRaw = raw; _btnChangeAt = now; return; }
    if ((now - _btnChangeAt) < BTN_DEBOUNCE_MS) return;

    if (raw != _btnStable) {
        _btnStable = raw;
        if (raw) {                       // premuto
            _btnArmed = true;
            _btnDownAt = now;
            if (_btnMode == MELODY_BTN_STOP) {
                _melodyEndReason = MELODY_END_STOP;
                _melodyAbort = true;
            }
        } else if (_btnArmed && _btnMode == MELODY_BTN_SNOOZE) {  // rilasciato prima della pressione lunga
            _melodyEndReason = MELODY_END_SNOOZE;
            _melodyAbort = true;
        }
        return;
    }
    if (_btnStable && _btnArmed && _btnMode == MELODY_BTN_SNOOZE &&
        (now - _btnDownAt) >= ALARM_STOP_PRESS_MS) {
        _melodyEndReason = MELODY_END_STOP;
        _melodyAbort = true;
    }
}

// Messaggio in attesa di scroll sulla matrice (consumato dal loop principale)
static volatile bool  _messagePending = false;
static String         _pendingMessage;

// Delay interrompibile da _melodyAbort; false se interrotto
static bool melodyAbortableDelay(uint32_t ms) {
    uint32_t start = millis();
    while ((millis() - start) < ms) {
        buttonPoll();
        if (_melodyAbort) return false;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return true;
}

static void melodyPlayerTask(void* param) {
    MelodyRequest req;
    for (;;) {
        // Blocca finche' non arriva una richiesta
        if (xQueueReceive(_melodyQueue, &req, portMAX_DELAY) != pdTRUE) continue;

        _melodyAbort  = false;
        _melodyActive = true;
        _melodyEndReason = MELODY_END_NONE;
        _btnMode = req.buttonMode;
        buttonPollReset();

        if (req.melodyId >= MELODY_COUNT) {
            _btnMode = MELODY_BTN_MAINLOOP;
            _melodyActive = false;
            _melodyDoneSeq = req.seq;
            continue;
        }
        MelodyInfo info;
        memcpy_P(&info, &MELODY_LIST[req.melodyId], sizeof(MelodyInfo));

        // Consegna il messaggio al loop principale per lo scroll (la sveglia lo gestisce da se')
        bool timed = (req.maxDurationMs > 0);
        if (!timed && req.message[0] != '\0') {
            _pendingMessage = String(req.message);
            _messagePending = true;
        }

        uint16_t reps = (req.repeatCount == 0) ? 1 : req.repeatCount;
        int wholenote = (60000 * 4) / info.tempo;

        uint32_t startMs = millis();

        // N ripetizioni, oppure in loop fino a maxDurationMs (sveglia)
        for (uint32_t r = 0; !_melodyAbort; r++) {
            if (timed ? (millis() - startMs >= req.maxDurationMs) : (r >= reps)) break;
            if (timed && r > 0 && !melodyAbortableDelay(1000)) break;  // breve pausa tra un giro e l'altro
            for (int n = 0; n < info.noteCount && !_melodyAbort; n++) {
                if (timed && (millis() - startMs >= req.maxDurationMs)) break;
                // Su ESP32 la PROGMEM e' mappata in memoria: dereferenziazione diretta sicura
                int pitch   = info.data[n * 2];
                int divider = info.data[n * 2 + 1];

                bool dotted = (divider < 0);
                int absdiv  = abs(divider);
                int noteDur = (absdiv > 0) ? (wholenote / absdiv) : 50;
                if (dotted) noteDur = (int)(noteDur * 1.5f);

                if (pitch == REST) {
                    ledcWrite(_FX_LEDC_CHANNEL, 0);
                } else {
                    ledcWriteTone(_FX_LEDC_CHANNEL, (double)pitch);
                }

                // Suono per il 90%, silenzio per il 10%
                if (!melodyAbortableDelay((uint32_t)(noteDur * 0.9f))) break;
                ledcWrite(_FX_LEDC_CHANNEL, 0);
                if (!melodyAbortableDelay((uint32_t)(noteDur * 0.1f))) break;
            }
        }

        ledcWrite(_FX_LEDC_CHANNEL, 0);

        if (timed && _melodyEndReason == MELODY_END_NONE)
            _melodyEndReason = _melodyAbort ? MELODY_END_ABORT : MELODY_END_TIMEOUT;

        _btnMode = MELODY_BTN_MAINLOOP;
        _melodyActive = false;
        _melodyDoneSeq = req.seq;
    }
}

void melodyPlayerInit() {
    _melodyQueue = xQueueCreate(1, sizeof(MelodyRequest));
    xTaskCreatePinnedToCore(
        melodyPlayerTask,   // funzione del task
        "melodyTask",       // nome
        4096,               // stack (byte)
        nullptr,            // parametri
        2,                  // priorita' (sopra il loop, default 1)
        nullptr,            // handle non necessario
        0                   // core 0 (il loop display gira sul core 1)
    );
}

void melodyPlayerAbort() {
    _melodyAbort = true;
}

bool melodyPlayerIsActive() {
    return _melodyActive;
}

void melodyPlayerEnqueue(const MelodyRequest& req) {
    if (_melodyQueue == nullptr) return;
    xQueueOverwrite(_melodyQueue, &req);
}

uint8_t melodyCount() {
    return MELODY_COUNT;
}

uint32_t melodyPlayerDoneSeq()   { return _melodyDoneSeq; }
uint8_t  melodyPlayerEndReason() { return _melodyEndReason; }

String melodyListJson(int page) {
    JsonDocument doc;
    JsonArray arr = doc["m"].to<JsonArray>();
    uint8_t from = 0, to = MELODY_COUNT;
    if (page >= 0) {
        from = page * MELODY_PAGE_SIZE;
        to = min<uint16_t>(MELODY_COUNT, from + MELODY_PAGE_SIZE);
        doc["p"] = page;
        doc["pc"] = (MELODY_COUNT + MELODY_PAGE_SIZE - 1) / MELODY_PAGE_SIZE;
    }
    for (uint8_t i = from; i < to; i++) {
        MelodyInfo info;
        memcpy_P(&info, &MELODY_LIST[i], sizeof(MelodyInfo));
        JsonObject o = arr.add<JsonObject>();
        o["i"] = info.id;
        o["n"] = info.name;
    }
    String json;
    serializeJson(doc, json);
    return json;
}

bool melodyPlayerMessagePending() {
    return _messagePending;
}

String melodyPlayerTakeMessage() {
    _messagePending = false;
    return _pendingMessage;
}
