#pragma once

#include <Arduino.h>

// Applicazione dei preset (modalita' + colori + reinizializzazione effetti)
// Preset 19 "Casuale (tutti)": a ogni minuto l'effetto (con i suoi colori salvati)
// di uno dei preset 0..18 scelto a caso
#define PRESET_RANDOM_ALL   19
#define PRESET_COUNT        20   // preset ciclati dal pulsante MODE (0..19)

class Presets {
public:
    static void apply(uint8_t preset);
    static void onMinuteChange();    // con PRESET_RANDOM_ALL sceglie un nuovo effetto
private:
    static void applyEffect(uint8_t preset);
    static void applyRandom();
};
