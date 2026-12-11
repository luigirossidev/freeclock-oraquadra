#include "app.h"
#include <WiFi.h>
#include <ArduinoOTA.h>
#include <ezTime.h>
#include <FastLED.h>
#include "state.h"
#include "config.h"
#include "fc_config.h"
#include "settings.h"
#include "network.h"
#include "time_utils.h"
#include "presets.h"
#include "buttons.h"
#include "clock_display.h"
#include "words_it.h"
#include "scroll_text.h"
#include "clock_colors.h"
#include "ble_config.h"
#include "melody_player.h"
#include "alarm_manager.h"
#include "daily_content.h"
#include "ota_helper.h"
#include "sound_effects.h"
#include "effects/effects.h"
#include "effects/digital_overlay.h"

static bool wifiConnected = false;
static bool ntpSynced = false;
static uint32_t lastStatusUpdate = 0;
static uint32_t lastPinScroll = 0;
static bool otaStarted = false;

// Nuovi tentativi WiFi in background quando la rete salvata non e' raggiungibile
// (es. dopo un blackout il router si riaccende dopo l'orologio)
#define WIFI_RETRY_INTERVAL_MS  120000   // ogni quanto ritentare
#define WIFI_RETRY_TIMEOUT_MS    15000   // quanto attendere la connessione
#define WIFI_HELP_INTERVAL_MS    30000   // ogni quanto riproporre il messaggio con il PIN
static uint32_t lastWifiRetry = 0;
static bool wifiRetryPending = false;

// Sincronizza NTP e applica la timezone configurata (da chiamare a WiFi connesso)
static void syncTimeAndTimezone() {
    setServer("pool.ntp.org");
    waitForSync(10);
    Network::applyTimezone();
    TimeUtils::updateCurrentTimeFromTZ();
    ntpSynced = true;

    Serial.print("Ora sincronizzata: ");
    Serial.print(currentHour);
    Serial.print(":");
    Serial.println(currentMinute);
}

// Senza WiFi: messaggio scorrevole con il PIN per configurare la rete dall'app
static void showWifiHelp() {
    String pin = String(bleGetPinCode());
    if (strlen(config.WIFI_SSID) == 0) {
        ScrollText::show("APP FREECLOCK - PIN " + pin, CRGB::Yellow, 50);
    } else {
        ScrollText::show(ScrollText::sanitize("WIFI " + String(config.WIFI_SSID) +
                         " NON RAGGIUNGIBILE - CONFIGURA CON APP FREECLOCK - PIN " + pin),
                         CRGB::Yellow, 50);
    }
    lastPinScroll = millis();
}

static void applyBrightnessForCurrentTime();

// Ora non disponibile (WiFi mai connesso): "HELP" rossa al posto dell'orologio
static void drawHelpWord() {
    FastLED.setBrightness(dayBrightness);  // la fascia oraria non e' nota
    FastLED.clear();
    ClockDisplay::displayWord(WORD_HELP, CRGB::Red);
    FastLED.show();
}

// Da chiamare appena il WiFi risulta connesso (al boot, da BLE o da un nuovo tentativo)
static void onWifiConnected() {
    wifiConnected = true;
    wifiRetryPending = false;
    WiFi.setSleep(true);   // modem sleep necessario per la coesistenza con il BLE
    WiFi.setAutoReconnect(true);
    if (!otaStarted) {
        Network::setupOTA();
        otaStarted = true;
    }
    if (!ntpSynced) syncTimeAndTimezone();
    applyBrightnessForCurrentTime();
    FastLED.clear();
    ClockDisplay::updateDisplay();  // via la scritta HELP, torna l'orologio
    buzzerPlay(S_CONNECTION);
    bleUpdateStatus();
}

// Ritenta in background la rete salvata, senza bloccare il loop
static void handleWifiRetry() {
    if (wifiConnected || strlen(config.WIFI_SSID) == 0) return;

    if (wifiRetryPending) {
        if (WiFi.status() == WL_CONNECTED) {
            Serial.println("WiFi connesso al nuovo tentativo, IP " + WiFi.localIP().toString());
            onWifiConnected();
        } else if (millis() - lastWifiRetry > WIFI_RETRY_TIMEOUT_MS) {
            Serial.println("Nuovo tentativo WiFi fallito");
            WiFi.disconnect(false);  // ferma i retry del driver, mantiene le credenziali
            wifiRetryPending = false;
        }
        return;
    }

    if (millis() - lastWifiRetry > WIFI_RETRY_INTERVAL_MS) {
        lastWifiRetry = millis();
        wifiRetryPending = true;
        Serial.println("Nuovo tentativo WiFi a: " + String(config.WIFI_SSID));
        WiFi.begin(config.WIFI_SSID, config.WIFI_PASSWORD);
    }
}

// Ricalcola luminosita'/spegnimento in base alla fascia oraria corrente
static void applyBrightnessForCurrentTime() {
    if (TimeUtils::isSleepTime()) {
        Serial.println("Fascia oraria: SPEGNIMENTO NOTTURNO");
        displayOff = true;
        intBrightness = 0;
        FastLED.clear();
        FastLED.show();
    } else {
        bool isNight = TimeUtils::isNightTime();
        intBrightness = isNight ? nightBrightness : dayBrightness;
        Serial.print("Fascia oraria: ");
        Serial.println(isNight ? "SERA" : "GIORNO");
    }
    FastLED.setBrightness(intBrightness);
}

// ==================== Sveglie ====================
// Il task delle melodie suona la sveglia e legge i pulsanti (risponde anche con il
// loop bloccato nello scroll); il loop avvia lo squillo, fa scorrere il messaggio,
// riaccende il display in spegnimento notturno e gestisce il posticipo a fine squillo.

static bool     alarmRinging = false;
static int8_t   alarmRingIdx = -1;
static uint32_t alarmRingSeq = 0;
static String   alarmRingMsg;
static bool     alarmButtonLock = false;      // ignora i pulsanti finche' non vengono rilasciati
static uint32_t alarmButtonReleasedAt = 0;
static uint32_t alarmLastCheck = 0;

static bool alarmRingDone() {
    return melodyPlayerDoneSeq() == alarmRingSeq;
}

static bool anyButtonDown() {
#if BUTTON_LOGIC_INVERTED == 1
    return !digitalRead(BUTTON_MODE) || !digitalRead(BUTTON_SEC);
#else
    return digitalRead(BUTTON_MODE) || digitalRead(BUTTON_SEC);
#endif
}

static void alarmStartRing(const AlarmRing& ring) {
    char hhmm[6];
    snprintf(hhmm, sizeof(hhmm), "%02u:%02u", ring.hour, ring.minute);
    alarmRingMsg = strlen(ring.msg) > 0 ? String(ring.msg) : String("SVEGLIA ") + hhmm;

    MelodyRequest req = {};
    req.melodyId      = ring.melody;
    req.maxDurationMs = ALARM_RING_MAX_MS;
    req.buttonMode    = ring.snooze ? MELODY_BTN_SNOOZE : MELODY_BTN_STOP;
    req.seq           = ++alarmRingSeq;

    if (melodyPlayerIsActive()) melodyPlayerAbort();  // la sveglia vince sul jukebox
    melodyPlayerEnqueue(req);

    alarmRinging = true;
    alarmRingIdx = ring.idx;
    alarmButtonLock = true;
    alarmButtonReleasedAt = 0;
    Serial.println("Sveglia " + String(ring.idx) + " in corso" + (ring.snooze ? " (posticipo abilitato)" : ""));
}

static void alarmEndRing() {
    alarmRinging = false;
    uint8_t reason = melodyPlayerEndReason();
    Serial.println("Sveglia terminata, motivo " + String(reason));

    if (reason == MELODY_END_SNOOZE) {
        alarmSnooze(alarmRingIdx);
        ScrollText::show("SVEGLIA POSTICIPATA DI " + String(ALARM_SNOOZE_MINUTES) + " MIN",
                         CRGB::Yellow, scrollTextSpeedMs);
    } else {
        alarmClearSnooze();
    }

    // Ripristina il display: spento in fascia notturna, altrimenti l'orologio
    FastLED.clear();
    if (displayOff) {
        FastLED.show();
    } else {
        FastLED.setBrightness(intBrightness);
        ClockDisplay::updateDisplay();
    }
}

// Da chiamare a ogni giro del loop; true se una sveglia sta suonando (il loop si ferma qui)
static bool handleAlarms() {
    if (alarmRinging && alarmRingDone()) alarmEndRing();

    // Pulsanti di nuovo liberi solo dopo 300 ms dal rilascio (copre il debounce)
    if (alarmButtonLock && !alarmRinging) {
        if (anyButtonDown()) {
            alarmButtonReleasedAt = 0;
        } else if (alarmButtonReleasedAt == 0) {
            alarmButtonReleasedAt = millis();
        } else if (millis() - alarmButtonReleasedAt > 300) {
            alarmButtonLock = false;
        }
    }

    if (!alarmRinging && millis() - alarmLastCheck >= 1000) {
        alarmLastCheck = millis();
        AlarmRing ring = alarmCheckDue();  // niente se l'ora non e' valida
        if (ring.idx >= 0) alarmStartRing(ring);
    }

    if (!alarmRinging) return false;

    // Messaggio in loop finche' suona (anche in spegnimento notturno)
    FastLED.setBrightness(dayBrightness);
    ScrollText::show(alarmRingMsg, CRGB::Orange, scrollTextSpeedMs, alarmRingDone);
    return true;
}

// Setup principale
void App::setup() {
   Serial.begin(115200);
   Serial.println("START");

   Settings::begin();   // SPIFFS + caricamento configurazione
   alarmInit();         // prima del BLE: la characteristic delle sveglie le legge

   // Luminosita' temporanea finche' non conosciamo l'ora
   intBrightness = dayBrightness;

   // =========================================================================
   // CONFIGURAZIONE PIN
   // =========================================================================

   #if BUTTON_LOGIC_INVERTED == 1
     pinMode(BUTTON_MODE, INPUT_PULLUP);
     pinMode(BUTTON_SEC, INPUT_PULLUP);
   #else
     pinMode(BUTTON_MODE, INPUT_PULLDOWN);
     pinMode(BUTTON_SEC, INPUT_PULLDOWN);
   #endif

   // =========================================================================
   // FASTLED
   // =========================================================================

   FastLED.addLeds<LED_TYPE, LED_PIN, COLOR_ORDER>(leds, NUM_LEDS)
          .setCorrection(TypicalLEDStrip);
   FastLED.setMaxPowerInVoltsAndMilliamps(5, LED_MAX_POWER_MA);

   FastLED.setBrightness(intBrightness);
   FastLED.clear();
   FastLED.show();

   // =========================================================================
   // BUZZER + JUKEBOX
   // =========================================================================

   buzzerInit(BUZZER_PIN);
   delay(100);
   buzzerPlay(S_HAPPY);
   melodyPlayerInit();

   // =========================================================================
   // BLE (sempre attivo per la configurazione dall'app FreeClock)
   // =========================================================================

   // Radio WiFi inizializzata prima del BLE per una corretta coesistenza
   // Credenziali solo in RAM: sono gia' in settings.json. Senza questo WiFi.begin()
   // scrive in flash (cache disabilitata) e, se l'ISR RMT di FastLED scatta in quel
   // momento, l'ESP32 va in panic ("Cache disabled but cached memory region accessed")
   WiFi.persistent(false);
   WiFi.mode(WIFI_STA);
   WiFi.disconnect();

   bleConfigInit();
   bleUpdateStatus();   // subito leggibile dall'app (la connessione WiFi + NTP puo' richiedere decine di secondi)

   // =========================================================================
   // WIFI + NTP
   // =========================================================================

   wifiConnected = Network::connect();

   if (wifiConnected) {
       onWifiConnected();
   } else {
       // Non configurato o rete non raggiungibile: HELP e poi il PIN per l'app
       drawHelpWord();
       delay(3000);
       showWifiHelp();
       lastWifiRetry = millis();
       bleUpdateStatus();
   }

   // =========================================================================
   // PRESET SALVATO
   // =========================================================================

   Serial.print("Applicazione preset salvato: ");
   Serial.println(currentPreset);

   Presets::apply(currentPreset);

   // per sovrascrivere i valori di default con quelli salvati dall'utente
   Settings::loadModeSettings(currentPreset);

   Serial.println("Setup completato!");
   Serial.println("=====================================");
}

// Gestione dei flag impostati dalle write BLE (gli effetti visivi si applicano
// qui, sul core del loop, mai nel task BLE)
static void handleBleRequests() {
    // Nuove credenziali WiFi o richiesta di riconnessione dall'app
    if (bleConfigNeedsReconnect()) {
        bleConfigClearReconnect();
        Serial.println("BLE: riconnessione WiFi richiesta");
        if (wifiConnected) {
            // Cambio rete da connesso: WiFi.disconnect() e' asincrono e subito dopo
            // lo stato risulta ancora WL_CONNECTED sulla rete vecchia. Un riavvio
            // riparte pulito con le credenziali nuove (gia' salvate in settings.json).
            Serial.println("Cambio rete WiFi: riavvio con le nuove credenziali");
            delay(1000);  // lascia completare la risposta BLE all'app
            ESP.restart();
        }
        wifiConnected = false;
        wifiRetryPending = false;
        WiFi.disconnect();
        if (Network::connect()) {
            onWifiConnected();
        } else {
            lastWifiRetry = millis();
            bleUpdateStatus();
        }
    }

    // Scansione reti WiFi richiesta dal wizard dell'app
    if (bleConfigNeedsScan()) {
        bleConfigClearScan();
        performWiFiScan();
    }

    // Cambio timezone
    if (bleConfigNeedsTimezoneUpdate()) {
        bleConfigClearTimezoneUpdate();
        Network::applyTimezone();
        TimeUtils::updateCurrentTimeFromTZ();
    }

    // Aggiornamento firmware dal server FreeClock
    if (bleConfigNeedsOTAUpdate()) {
        bleConfigClearOTAUpdate();
        if (wifiConnected) {
            checkAndUpdateFirmware();
        }
    }

    // Impostazioni orologio cambiate (preset, colore, luminosita', fasce, power)
    if (bleConfigNeedsClockApply()) {
        bool presetChanged = bleConfigPresetChanged();
        bleConfigClearClockApply();

        if (presetChanged) {
            Presets::apply(currentPreset);
            Settings::loadModeSettings(currentPreset);
        }

        if (displayOff && !sleepModeEnabled) {
            // Spegnimento manuale da app (power off)
            FastLED.clear();
            FastLED.show();
        } else if (TimeUtils::isSleepTime()) {
            displayOff = true;
            FastLED.clear();
            FastLED.show();
        } else if (!displayOff) {
            intBrightness = TimeUtils::isNightTime() ? nightBrightness : dayBrightness;
            FastLED.setBrightness(intBrightness);
            ClockDisplay::updateDisplay();
        }
    }

    // Impostazioni testo scorrevole cambiate
    if (bleConfigNeedsScrollApply()) {
        bleConfigClearScrollApply();
        scrollTextInitialized = false;
        scrollTextOffset = MATRIX_WIDTH;
        if (!scrollEnabled) {
            // Ferma subito lo scroll e torna all'orologio
            scrollPauseActive = false;
            FastLED.clear();
            ClockDisplay::showCurrentTime();
            FastLED.show();
        }
    }

    // Jukebox: accoda la melodia al task player (core 0)
    if (bleConfigNeedsMelodyPlay()) {
        MelodyRequest req = bleConfigGetMelody();
        bleConfigClearMelodyPlay();
        if (!alarmRinging) {  // ignorata mentre suona una sveglia
            if (melodyPlayerIsActive()) melodyPlayerAbort();  // la nuova melodia sostituisce quella in corso
            melodyPlayerEnqueue(req);
        }
    }

    // Messaggio del jukebox da far scorrere sulla matrice
    if (melodyPlayerMessagePending() && !displayOff) {
        String msg = melodyPlayerTakeMessage();
        ScrollText::show(ScrollText::sanitize(msg), CRGB::HotPink, scrollTextSpeedMs);
    }
}

void App::loop() {

// Aggiorna ezTime (NTP, DST) e le variabili usate dal display
    events();                 // ezTime
    TimeUtils::updateCurrentTimeFromTZ();  // allinea currentHour/Minute/Second a myTZ

// Richieste arrivate via BLE dall'app FreeClock
    handleBleRequests();

// Sveglie: mentre suona il resto del loop (contenuti, scroll, effetti) e' sospeso
    if (handleAlarms()) return;

// Frase/indovinello del giorno (fetch giornaliero + richieste del pulsante SEC)
    DailyContent::handle();

// Stato BLE per l'app ogni 10 secondi
    if (millis() - lastStatusUpdate > 10000) {
        lastStatusUpdate = millis();
        bleUpdateStatus();
    }

// Senza WiFi: nuovi tentativi in background e PIN riproposto sulla matrice
    handleWifiRetry();
    if (!wifiConnected && millis() - lastPinScroll > WIFI_HELP_INTERVAL_MS) {
        showWifiHelp();
    }

// Ora non ancora sincronizzata: niente orologio (sarebbe mezzanotte), solo HELP
    if (!ntpSynced) {
        static uint32_t lastHelpDraw = 0;
        if (millis() - lastHelpDraw > 1000) {
            lastHelpDraw = millis();
            drawHelpWord();
        }
        return;
    }

// Gestione luminosita' giorno/sera e spegnimento notturno
static bool wasNightTime = false;
static bool wasSleepTime = false;
bool currentlyNightTime = TimeUtils::isNightTime();
bool currentlySleepTime = TimeUtils::isSleepTime();

    // Gestione spegnimento notturno automatico
    if (currentlySleepTime != wasSleepTime) {
       if (currentlySleepTime) {
           Serial.println("Entrata in modalità spegnimento notturno");
           displayOff = true;
           FastLED.clear();
           FastLED.show();
       } else {
           Serial.println("Uscita da modalità spegnimento notturno");
           displayOff = false;
           intBrightness = TimeUtils::isNightTime() ? nightBrightness : dayBrightness;
           FastLED.setBrightness(intBrightness);
           ClockDisplay::updateDisplay();
       }
       wasSleepTime = currentlySleepTime;
    }
    // Aggiorna la luminosità solo quando cambia la fascia oraria (e non siamo in sleep)
    if (!currentlySleepTime && currentlyNightTime != wasNightTime) {
       intBrightness = currentlyNightTime ? nightBrightness : dayBrightness;
       FastLED.setBrightness(intBrightness);
       Serial.print("Cambio fascia oraria - nuova luminosità: ");
       Serial.println(intBrightness);
       wasNightTime = currentlyNightTime;
    }
    if (scrollEnabled) {
        ScrollText::update();
        yield();

        // secondi / seconds
        if (scrollPauseActive && !pauseDelayActive) {
            return;  // Schermo spento per 2 secondi
        }

        // Se siamo in pausa MA il flag è disattivo, tieni schermo spento
        if (scrollPauseActive && !scrollShowPresetDuringPause) {
            FastLED.clear();
            FastLED.show();
            return;  // Schermo spento durante tutta la pausa
}

        // preset / preset
        if (scrollPauseActive && scrollShowPresetDuringPause && pauseDelayActive) {
            // Imposta il mode corretto se è cambiato
            if (lastPresetDuringPause != currentPreset) {
                lastPresetDuringPause = currentPreset;
                Presets::apply(currentPreset);
                Settings::loadModeSettings(currentPreset);
            }
            // preset / preset
        } else if (!scrollPauseActive) {
            return;  // Durante lo scroll, blocca il resto
        }
    }
   DigitalOverlay::handle();
   static uint32_t lastUpdate = 0;
   static uint32_t lastButtonCheck = 0;
   uint32_t currentMillis = millis();

   if(WiFi.status() == WL_CONNECTED) {
       ArduinoOTA.handle();
       events();
   }

   if(currentMillis - lastButtonCheck > 50) {
       if (!alarmButtonLock) Buttons::check();  // dopo una sveglia, finche' i pulsanti non sono rilasciati
       lastButtonCheck = currentMillis;
   }

   if(WiFi.status() == WL_CONNECTED && currentMillis - lastUpdate > 1000) {
       uint8_t newHour = myTZ.hour();
       uint8_t newMinute = myTZ.minute();
       currentSecond = myTZ.second();

       // Controlla se è cambiato il minuto - resetta gli effetti
       if(newMinute != currentMinute || newHour != currentHour) {
           currentHour = newHour;
           currentMinute = newMinute;

           Effects::onMinuteChange();
       }

       lastUpdate = currentMillis;
   }

   // "Casuale (tutti)": nuovo effetto a ogni minuto. Serve un contatore dedicato:
   // currentMinute e' gia' aggiornato a inizio loop, il confronto qui sopra
   // quasi sempre non vede il cambio.
   static int lastRandomMinute = -1;
   if (lastRandomMinute != currentMinute) {
       if (lastRandomMinute >= 0) Presets::onMinuteChange();
       lastRandomMinute = currentMinute;
   }

    // Applica la luminosità solo se non siamo in modalità sleep
   if (!currentlySleepTime) {
       FastLED.setBrightness(intBrightness);
   }

if (!displayOff) {
    // Aggiorna il colore rainbow (cicla attraverso lo spettro)
    if (textRainbowMode && currentMillis - lastRainbowUpdate > RAINBOW_SPEED) {
        rainbowHue += 3;  // Incrementa per scorrere i colori
        lastRainbowUpdate = currentMillis;
    }

    Effects::update(currentMillis);
    yield();
}
   yield();
}
