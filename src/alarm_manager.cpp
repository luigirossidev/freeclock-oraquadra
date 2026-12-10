#include "alarm_manager.h"
#include <SPIFFS.h>
#include <ezTime.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "state.h"
#include "scroll_text.h"
#include "melody_player.h"   // melodyCount(): MelodyList.h non va incluso qui (dati static duplicati)

#define ALARM_FILE          "/alarms.json"
#define ALARM_FIRE_WINDOW_S 120     // suona anche se il loop e' rimasto occupato fino a 2 minuti

struct Alarm {
    bool    used;
    bool    on;
    uint8_t hour;
    uint8_t minute;
    uint8_t days;                   // bit 0 = domenica ... bit 6 = sabato; 0 = una volta
    uint8_t melody;
    bool    snooze;                 // posticipo abilitato (default no)
    char    msg[ALARM_MSG_MAX + 1];
};

static Alarm    _alarms[ALARM_MAX];
static uint32_t _alarmLastFired[ALARM_MAX];  // AAAAMMGG dell'ultimo squillo, evita doppi squilli
static SemaphoreHandle_t _alarmMutex = nullptr;

// Stato del posticipo
static int8_t   _snoozeIdx = -1;
static time_t   _snoozeUntil = 0;            // UTC
static uint8_t  _snoozeCount = 0;

// Le callback BLE girano nel task NimBLE, la pianificazione nel loop principale
class AlarmLock {
  public:
    AlarmLock()  { xSemaphoreTake(_alarmMutex, portMAX_DELAY); }
    ~AlarmLock() { xSemaphoreGive(_alarmMutex); }
};

bool alarmTimeValid() {
    return timeStatus() != timeNotSet && myTZ.year() >= 2024;
}

// Maiuscole e accentate convertite come per il testo scorrevole (il font non ha accenti)
static void alarmSanitizeMsg(const char* in, char* out, size_t outSize) {
    String s = ScrollText::sanitize(String(in));
    strlcpy(out, s.c_str(), outSize);
}

// ==================== Persistenza ====================

static void alarmSaveLocked() {
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (uint8_t i = 0; i < ALARM_MAX; i++) {
        const Alarm& a = _alarms[i];
        if (!a.used) continue;
        JsonObject o = arr.add<JsonObject>();
        o["id"] = i;
        o["on"] = a.on;
        o["h"] = a.hour;
        o["m"] = a.minute;
        o["d"] = a.days;
        o["mel"] = a.melody;
        o["snz"] = a.snooze;
        o["msg"] = a.msg;
    }
    File f = SPIFFS.open(ALARM_FILE, FILE_WRITE);
    if (!f) { Serial.println("Sveglie: impossibile scrivere " ALARM_FILE); return; }
    serializeJson(doc, f);
    f.close();
}

void alarmInit() {
    if (_alarmMutex == nullptr) _alarmMutex = xSemaphoreCreateMutex();
    memset(_alarms, 0, sizeof(_alarms));
    memset(_alarmLastFired, 0, sizeof(_alarmLastFired));

    if (!SPIFFS.exists(ALARM_FILE)) return;  // nessuna sveglia
    File f = SPIFFS.open(ALARM_FILE, "r");
    if (!f) return;
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) { Serial.println("Sveglie: " ALARM_FILE " non valido"); return; }

    uint8_t n = 0;
    for (JsonObject o : doc.as<JsonArray>()) {
        int id = o["id"] | -1;
        if (id < 0 || id >= ALARM_MAX) continue;
        Alarm& a = _alarms[id];
        a.used   = true;
        a.on     = o["on"] | false;
        a.hour   = (o["h"] | 0) % 24;
        a.minute = (o["m"] | 0) % 60;
        a.days   = (o["d"] | 0) & 0x7F;
        a.melody = o["mel"] | 0;
        if (a.melody >= melodyCount()) a.melody = 0;
        a.snooze = o["snz"] | false;
        alarmSanitizeMsg(o["msg"] | "", a.msg, sizeof(a.msg));
        n++;
    }
    Serial.println("Sveglie caricate: " + String(n));
}

// ==================== Modifica (dal BLE) ====================

uint8_t alarmCount() {
    AlarmLock lock;
    uint8_t n = 0;
    for (uint8_t i = 0; i < ALARM_MAX; i++) if (_alarms[i].used) n++;
    return n;
}

bool alarmToJson(uint8_t k, JsonObject out) {
    AlarmLock lock;
    for (uint8_t i = 0; i < ALARM_MAX; i++) {
        if (!_alarms[i].used) continue;
        if (k-- > 0) continue;
        const Alarm& a = _alarms[i];
        out["id"] = i;
        out["on"] = a.on;
        out["h"] = a.hour;
        out["m"] = a.minute;
        out["d"] = a.days;
        out["mel"] = a.melody;
        out["snz"] = a.snooze;
        out["msg"] = a.msg;
        return true;
    }
    return false;
}

int alarmSet(JsonObjectConst in) {
    int id = in["id"] | -1;
    int h = in["h"] | -1, m = in["m"] | -1, mel = in["mel"] | -1;
    if (h < 0 || h > 23 || m < 0 || m > 59 || mel < 0 || mel >= melodyCount()) return -1;

    AlarmLock lock;
    if (id < 0) {
        for (uint8_t i = 0; i < ALARM_MAX; i++) if (!_alarms[i].used) { id = i; break; }
        if (id < 0) return -1;  // piene
    } else if (id >= ALARM_MAX) {
        return -1;
    }
    Alarm& a = _alarms[id];
    a.used   = true;
    a.on     = in["on"] | true;
    a.hour   = h;
    a.minute = m;
    a.days   = (in["d"] | 0) & 0x7F;
    a.melody = mel;
    a.snooze = in["snz"] | false;
    alarmSanitizeMsg(in["msg"] | "", a.msg, sizeof(a.msg));
    _alarmLastFired[id] = 0;
    if (_snoozeIdx == id) _snoozeIdx = -1;  // modificata: dimentica un posticipo in sospeso
    alarmSaveLocked();
    return id;
}

bool alarmDelete(int id) {
    if (id < 0 || id >= ALARM_MAX) return false;
    AlarmLock lock;
    if (!_alarms[id].used) return false;
    memset(&_alarms[id], 0, sizeof(Alarm));
    _alarmLastFired[id] = 0;
    if (_snoozeIdx == id) _snoozeIdx = -1;
    alarmSaveLocked();
    return true;
}

// ==================== Pianificazione (dal loop principale) ====================

AlarmRing alarmCheckDue() {
    AlarmRing ring = {};
    ring.idx = -1;
    if (!alarmTimeValid()) return ring;

    AlarmLock lock;

    // Sveglia posticipata di nuovo in scadenza
    if (_snoozeIdx >= 0 && now() >= _snoozeUntil) {
        int8_t i = _snoozeIdx;
        _snoozeIdx = -1;
        if (_alarms[i].used) ring.idx = i;
    }

    if (ring.idx < 0) {
        uint32_t today = (uint32_t)myTZ.year() * 10000 + myTZ.month() * 100 + myTZ.day();
        int secOfDay = myTZ.hour() * 3600 + myTZ.minute() * 60 + myTZ.second();
        uint8_t wdBit = 1 << (myTZ.weekday() - 1);  // ezTime weekday(): 1 = domenica

        for (uint8_t i = 0; i < ALARM_MAX; i++) {
            Alarm& a = _alarms[i];
            if (!a.used || !a.on || _alarmLastFired[i] == today) continue;
            if (a.days != 0 && !(a.days & wdBit)) continue;
            int at = a.hour * 3600 + a.minute * 60;
            if (secOfDay < at || secOfDay >= at + ALARM_FIRE_WINDOW_S) continue;

            _alarmLastFired[i] = today;
            if (a.days == 0) {  // una volta: si disattiva dopo aver suonato
                a.on = false;
                alarmSaveLocked();
            }
            _snoozeCount = 0;
            ring.idx = i;
            break;
        }
    }

    if (ring.idx >= 0) {
        const Alarm& a = _alarms[ring.idx];
        ring.melody = a.melody;
        ring.snooze = a.snooze && _snoozeCount < ALARM_SNOOZE_MAX_COUNT;
        ring.hour = a.hour;
        ring.minute = a.minute;
        strlcpy(ring.msg, a.msg, sizeof(ring.msg));
    }
    return ring;
}

void alarmSnooze(int8_t idx) {
    AlarmLock lock;
    _snoozeIdx = idx;
    _snoozeUntil = now() + ALARM_SNOOZE_MINUTES * 60;
    _snoozeCount++;
}

void alarmClearSnooze() {
    AlarmLock lock;
    _snoozeIdx = -1;
    _snoozeCount = 0;
}
