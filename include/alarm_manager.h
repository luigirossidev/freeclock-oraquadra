#pragma once

// Sveglie impostate dall'app (BLE), salvate su SPIFFS (/alarms.json).
// Porting di AlarmManager.h di FreeClock: stesso protocollo JSON, ora locale da ezTime (myTZ).
// Una sveglia suona solo con l'ora valida (sincronizzata via NTP almeno una volta).

#include <Arduino.h>
#include <ArduinoJson.h>

#define ALARM_MAX               10                       // numero massimo di sveglie
#define ALARM_MSG_MAX           48                       // lunghezza massima del messaggio
#define ALARM_RING_MAX_MS       (30UL * 60UL * 1000UL)   // la melodia va in loop per massimo 30 minuti
#define ALARM_STOP_PRESS_MS     2000                     // con il posticipo: tieni premuto 2 s per spegnere
#define ALARM_SNOOZE_MINUTES    9
#define ALARM_SNOOZE_MAX_COUNT  3                        // dopo 3 posticipi la pressione spegne

struct AlarmRing {
    int8_t  idx;        // -1 = niente da suonare
    uint8_t melody;
    bool    snooze;     // posticipo consentito per questo squillo
    char    msg[ALARM_MSG_MAX + 1];
    uint8_t hour, minute;
};

void alarmInit();                           // carica /alarms.json (dopo il mount di SPIFFS)
bool alarmTimeValid();                      // ora sincronizzata: le sveglie possono suonare

// Modifica (dal BLE)
uint8_t alarmCount();
bool    alarmToJson(uint8_t k, JsonObject out);   // k-esima sveglia usata; false se non c'e'
int     alarmSet(JsonObjectConst in);             // crea (id < 0) o aggiorna; id oppure -1
bool    alarmDelete(int id);

// Pianificazione (dal loop principale, al massimo una volta al secondo)
AlarmRing alarmCheckDue();
void      alarmSnooze(int8_t idx);
void      alarmClearSnooze();
