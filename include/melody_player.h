#pragma once

// MelodyPlayer — task FreeRTOS (core 0) che suona le melodie del jukebox sul buzzer.
// Adattato da FreeClock: il messaggio associato viene fatto scorrere sulla matrice
// dal loop principale (vedi App::loop), non dal task.

#include <Arduino.h>

// Gestione dei pulsanti durante la riproduzione
#define MELODY_BTN_MAINLOOP 0   // jukebox: la ferma il loop principale (Buttons::check)
#define MELODY_BTN_STOP     1   // sveglia: qualsiasi pressione spegne
#define MELODY_BTN_SNOOZE   2   // sveglia: pressione breve = posticipo, lunga = spegne

// Come e' terminata una riproduzione a tempo (sveglia)
#define MELODY_END_NONE     0
#define MELODY_END_STOP     1   // spenta con il pulsante
#define MELODY_END_SNOOZE   2   // posticipata con il pulsante
#define MELODY_END_TIMEOUT  3   // trascorso maxDurationMs
#define MELODY_END_ABORT    4   // interrotta dal codice

#define MELODY_PAGE_SIZE    10  // melodie per pagina nella lista BLE

struct MelodyRequest {
    uint8_t  melodyId;
    char     message[256];   // buffer fisso, nessuna allocazione heap
    uint16_t repeatCount;    // quante volte suonare (0 = una volta)
    uint32_t maxDurationMs;  // > 0: melodia in loop finche' non scade (sveglia)
    uint8_t  buttonMode;     // MELODY_BTN_*
    uint32_t seq;            // id della richiesta, riportato da melodyPlayerDoneSeq()
};

void   melodyPlayerInit();
void   melodyPlayerAbort();
bool   melodyPlayerIsActive();
void   melodyPlayerEnqueue(const MelodyRequest& req);
uint8_t melodyCount();
// Lista per la characteristic BLE: page < 0 = lista completa (app precedenti, oltre
// i 512 byte arriva troncata); page >= 0 = {"m":[...],"p":page,"pc":pagine}
String melodyListJson(int page = -1);

// Esito delle riproduzioni a tempo (sveglia)
uint32_t melodyPlayerDoneSeq();     // seq dell'ultima richiesta terminata
uint8_t  melodyPlayerEndReason();   // MELODY_END_* dell'ultima richiesta

// Messaggio da far scorrere sulla matrice (consumato dal loop principale)
bool   melodyPlayerMessagePending();
String melodyPlayerTakeMessage();
