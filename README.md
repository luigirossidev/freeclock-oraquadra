<div align="center">
<h2>FreeClock Oraquadra</h2>

[![PlatformIO](https://img.shields.io/badge/PlatformIO-FF7F00?logo=platformio&logoColor=white)](#)
[![ESP32](https://img.shields.io/badge/ESP32-E7352C?logo=espressif&logoColor=white)](#)
[![Arduino](https://img.shields.io/badge/Arduino-00878F?logo=arduino&logoColor=white)](#)
[![BLE](https://img.shields.io/badge/BLE-0082FC?logo=bluetooth&logoColor=white)](#)
[![FastLED](https://img.shields.io/badge/FastLED-WS2812B-8A2BE2)](#)
[![Licenza](https://img.shields.io/badge/Licenza-CC_BY--NC_4.0-lightgrey)](#-licenza)

<a href="https://github.com/Matese-Makers/FreeClock">
<img alt="Progetto FreeClock" src="./gh-assets/FreeClock_project.png" width="300">
</a>

<p><em>L'orologio a parole <strong>Oraquadra 2</strong> entra nell'ecosistema <a href="https://github.com/Matese-Makers/FreeClock"><strong>FreeClock</strong></a>: si configura interamente dallo smartphone via Bluetooth, suona melodie e mostra la frase e l'indovinello del giorno.</em></p>

</div>

## 💡 Panoramica

**FreeClock Oraquadra** è il firmware per l'orologio a parole [Oraquadra 2][oraquadra-url] di Davide Gatti (Survival Hacking), portato su **PlatformIO** e su una normale **ESP32 DevKit**, e reso compatibile con l'app **FreeClock Mobile**.

L'orologio scrive l'ora in italiano accendendo le parole su una matrice LED 16×16 (es. *"SONO LE DIECI E VENTI"*), con effetti grafici animati.\
Non ci sono web server né captive portal: tutta la configurazione (WiFi, fuso orario, colori, effetti, luminosità…) si fa dall'app FreeClock tramite **Bluetooth Low Energy**. L'app lo riconosce automaticamente come dispositivo di tipo `oraquadra`.

### 🕰️ Orologio a parole

- 🔤 **Ora scritta in italiano** su matrice 16×16 WS2812B (256 LED)
- ✨ **12 effetti**: Fade, Slow, Fast, Matrix, Matrix 2, Tron, Moto, Galaga, Pac-Man, Digitale, Goccia (onde concentriche), Arcobaleno
- 🎨 **Colori per preset** salvati separatamente per ogni effetto
- 🔢 **Quadrante digitale alternato** con intervallo e durata regolabili
- 📜 **Testo scorrevole** personalizzabile, con data e ora anche in forma testuale
- 🌙 **Luminosità per fasce orarie** giorno / sera / notte

### 🔗 Integrazione FreeClock

- 📱 **Configurazione via app** FreeClock Mobile, con la stessa procedura guidata di FreeClock
- 🔐 **PIN BLE a 6 cifre** mostrato sulla matrice per l'associazione
- 📶 **Scansione delle reti WiFi** direttamente dall'app
- 🌍 **Fuso orario POSIX** con ora legale, sincronizzazione NTP
- 💬 **Frase del giorno** e 🧩 **indovinello del giorno** dal server FreeClock
- 🎵 **Jukebox**: 28 melodie su buzzer passivo, avviabili dall'app
- 🔄 **Aggiornamenti firmware OTA** dal server FreeClock, avviati dall'app
- 💾 **Impostazioni su SPIFFS** (`/settings.json`, stesso formato di FreeClock)

Le funzioni meteo, notizie e brand di FreeClock non esistono su questo dispositivo: l'app non le propone.

## 🧰 Hardware

| Componente | Dettaglio |
|---|---|
| Microcontrollore | ESP32 DevKit (board `esp32dev`) |
| Display | Matrice LED 16×16 WS2812B, 256 LED |
| Pulsanti | 2 pulsanti normalmente aperti (MODE e SEC) |
| Audio | Buzzer **passivo** |
| Alimentazione | 5V, almeno 4 A per l'uso definitivo (vedi [Alimentazione](#-alimentazione)) |
| Varie | Resistenza 330 Ω, condensatore 1000 µF ≥ 6,3 V |

Il guscio stampabile in 3D, lo schema originale e la mascherina delle parole si trovano nel repository [Oraquadra 2][oraquadra-url] (riferimento: versione v1.2.8).

## 🔌 Collegamenti

| ESP32 | Collegato a | Note |
|---|---|---|
| **GPIO 5** | **DIN** della matrice (connettore IN) | Resistenza da 330 Ω in serie, vicino alla matrice |
| **GND** | GND matrice e alimentatore | **Massa comune obbligatoria** tra ESP32, matrice e alimentatore |
| **VIN (5V)** | +5V alimentatore | Facoltativo: alimenta l'ESP32 dallo stesso alimentatore. **Mai sul pin 3V3** |
| **GPIO 18** | Pulsante MODE → GND | Pull-up interno, nessuna resistenza esterna |
| **GPIO 19** | Pulsante SEC → GND | Pull-up interno, nessuna resistenza esterna |
| **GPIO 25** | Buzzer passivo (+) | Il polo (–) va a GND |

```
                 ┌────────────────────┐
Alimentatore 5V  │                    │
  (+) ───────────┼──► rosso centrale  │
  (–) ───┬───────┼──► nero centrale   │   Matrice 16×16 WS2812B
         │       │                    │
         │       │    connettore IN:  │
ESP32    │       │                    │
  GND ───┴───────┼──► GND             │
  GPIO 5 ──[330Ω]┼──► DIN             │
                 └────────────────────┘

ESP32 GPIO 18 ──► pulsante MODE ──► GND
ESP32 GPIO 19 ──► pulsante SEC  ──► GND
ESP32 GPIO 25 ──► buzzer passivo (+), (–) ──► GND
```

I pin si cambiano in [`include/config.h`](include/config.h).

### 🧵 I fili della matrice

La matrice ha tre gruppi di fili:

- **Connettore IN** (3 pin: +5V, DIN, GND): è l'ingresso e va collegato all'ESP32. Lo riconosci dalla scritta **DIN** o dalle frecce stampate sul retro del circuito.
- **Coppia centrale rosso/nero**: è l'alimentazione e va all'alimentatore 5V.
- **Connettore OUT** (DOUT): serve solo per collegare un'altra matrice in cascata. Va lasciato libero.

### ⚡ Alimentazione

- **Con alimentatore dedicato** (consigliato per l'uso definitivo): alimentatore 5V da almeno 4 A, con un condensatore da 1000 µF tra +5V e GND vicino ai fili centrali. Poi alza `LED_MAX_POWER_MA` in [`include/config.h`](include/config.h) (es. `3000` con un alimentatore da 4 A).
- **Solo da USB** (va bene per sviluppo e prove): collega il +5V della matrice al pin **VIN** dell'ESP32. Il firmware limita i LED a `LED_MAX_POWER_MA` (500 mA di default): oltre quel valore FastLED abbassa da sola la luminosità, così l'ESP32 non va in brownout. Meglio un caricatore USB da 2 A che la porta del PC.

> **Livelli logici:** l'ESP32 manda i dati a 3,3 V e di solito la matrice li legge senza problemi. Se vedi sfarfallii o colori casuali, aggiungi un level shifter (es. 74AHCT125) sul filo dati.

### 🔘 Pulsanti

| Azione | Effetto |
|---|---|
| **MODE**, pressione breve | Cambia preset / effetto |
| **MODE**, tenuto 6 s | Attiva o disattiva il quadrante digitale alternato |
| **SEC**, pressione breve | Mostra la frase del giorno; una seconda pressione mostra l'indovinello |
| **SEC**, tenuto 6 s | Fa scorrere il PIN BLE per l'associazione con l'app |
| **MODE + SEC**, tenuti 5 s | Factory reset: cancella la configurazione e riavvia |

Per pulsanti touch (che portano il pin a VCC) imposta `BUTTON_LOGIC_INVERTED` a `0` in [`include/config.h`](include/config.h).

## 🚀 Come iniziare

### Requisiti

- **PlatformIO** (estensione di VS Code o CLI)
- L'hardware descritto sopra, collegato come in [Collegamenti](#-collegamenti)
- L'app **FreeClock Mobile** sullo smartphone

### Installazione

1. **Clona il repository:**

   ```bash
   git clone https://github.com/luigirossidev/freeclock-oraquadra.git
   cd freeclock-oraquadra
   ```

2. **Apri il progetto in VS Code** con l'estensione PlatformIO: viene riconosciuto automaticamente (ambiente `esp32dev`).

3. **Compila e carica:** collega l'ESP32 via USB e usa **esp32dev → General → Upload and Monitor**, oppure da terminale:

   ```bash
   pio run                          # compila
   pio run --target upload          # carica via USB
   pio device monitor --baud 115200 # monitor seriale
   ```

> **Nota:** se sulla scheda c'era un altro firmware, cancella prima la memoria flash: icona PlatformIO nella barra laterale → `esp32dev` → **Platform** → **Erase Flash**.

### Primo avvio

1. La matrice fa scorrere il **PIN BLE** (riproposto ogni 60 s finché il dispositivo non è configurato)
2. Apri **FreeClock Mobile** → **Aggiungi dispositivo** → il dispositivo compare come `FreeClock-OQ-XXXX`
3. Inserisci il PIN a 6 cifre mostrato sulla matrice
4. Scegli la rete WiFi e il fuso orario
5. L'orologio sincronizza l'ora via NTP e comincia a scrivere l'ora

Dal dettaglio del dispositivo nell'app si regolano poi preset, effetti e colori, luminosità e fasce orarie, testo scorrevole, quadrante digitale, frase e indovinello del giorno, jukebox, WiFi, fuso orario e aggiornamento firmware.

## 📱 App FreeClock Mobile

<div align="center">
<img alt="Schermate di FreeClock Mobile" src="./gh-assets/mobile-screens-it.webp" width="700">
</div>

<p align="center">
<a href="https://play.google.com/store/apps/details?id=net.luigirossi.freeclock">
  <img alt="Disponibile su Google Play" src="https://upload.wikimedia.org/wikipedia/commons/7/78/Google_Play_Store_badge_EN.svg" height="50">
</a>
&nbsp;&nbsp;
<a href="https://apps.apple.com/app/id6780427119">
  <img alt="Scarica su App Store" src="https://upload.wikimedia.org/wikipedia/commons/3/3c/Download_on_the_App_Store_Badge.svg" height="50">
</a>
</p>

Codice sorgente: [freeclock-mobile][mobile-url]

## 🔄 Aggiornamenti firmware

- **Dall'app**: pagina **Aggiorna dispositivo**, quando il server FreeClock pubblica un nuovo firmware per `device=oraquadra`. L'avanzamento è mostrato sulla matrice.
- **Via rete locale** (sviluppo), dopo il primo flash via USB:

  ```bash
  pio run --target upload --upload-port <ip-esp32>
  ```

## 🎵 Melodie del jukebox

Baby Elephant Walk, Brahms Lullaby, Doom E1M1, Für Elise, Game of Thrones, Happy Birthday, Harry Potter, Imperial March, Keyboard Cat, Merry Christmas, Minuet in G, Never Gonna Give You Up, Nokia Ringtone, Ode to Joy, Pac-Man, Pink Panther, Silent Night, Star Trek, Star Wars, Super Mario Bros, Take On Me, Tetris Theme, The Godfather, Zelda Lullaby, Zelda Theme, Rose Rosse, The Flintstones, Beverly Hills Cop.

## ⚙️ Tecnologie

| Libreria | Versione | Uso |
|---|---|---|
| [FastLED](https://github.com/FastLED/FastLED) | ^3.10.3 | Controllo della matrice WS2812B |
| [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) | ^2.1.2 | Server BLE di configurazione (app FreeClock) |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | ^7.2.2 | Protocollo JSON BLE e impostazioni su SPIFFS |
| [ezTime](https://github.com/ropg/ezTime) | ^0.8.3 | Sincronizzazione NTP e fuso orario POSIX |
| EasyOTA | in `lib/` | Aggiornamento firmware dal server FreeClock |

Le librerie `WiFi`, `HTTPClient`, `ArduinoOTA` e `SPIFFS` fanno parte del framework ESP32 Arduino. La tabella delle partizioni è `min_spiffs.csv`, necessaria per far stare insieme BLE, WiFi e OTA.

<details>
<summary><strong>📂 Struttura del codice</strong></summary>

```
include/                       src/
  config.h        pin, matrice, ID effetti, limite corrente LED
  fc_config.h     configurazione persistente su SPIFFS            fc_config.cpp
  ble_config.h    server BLE compatibile con l'app FreeClock      ble_config.cpp
  melody_player.h jukebox: melodie su buzzer (28 brani)           melody_player.cpp
  melody_assets/  archivio melodie (PROGMEM, da FreeClock)
  sound_effects.h effetti sonori del buzzer
  daily_content.h frase e indovinello del giorno                  daily_content.cpp
  ota_helper.h    aggiornamento firmware dal server FreeClock     ota_helper.cpp
  state.h         stato globale condiviso                         state.cpp
  words_it.h      tabelle delle parole italiane (PROGMEM)         words_it.cpp
  fonts.h         font 5x7 e 3x5 (PROGMEM)                        fonts.cpp
  clock_colors.h  gestione colori                                 clock_colors.cpp
  led_canvas.h    mapping serpentina della matrice, caratteri     led_canvas.cpp
  time_utils.h    fasce orarie, NTP                               time_utils.cpp
  settings.h      persistenza delle impostazioni                  settings.cpp
  clock_display.h orologio a parole                               clock_display.cpp
  scroll_text.h   testo scorrevole                                scroll_text.cpp
  network.h       WiFi, OTA in rete locale                        network.cpp
  buttons.h       pulsanti fisici                                 buttons.cpp
  presets.h       applicazione dei preset                         presets.cpp
  app.h           setup() e loop() dell'applicazione              app.cpp
  effects/        un file per effetto + dispatch
lib/EasyOta       libreria OTA da server (da FreeClock)
src/main.cpp      changelog + setup()/loop() che delegano ad App
docs/             piano dell'integrazione FreeClock
```

</details>

## 🌐 Ecosistema FreeClock

Questo firmware fa parte del progetto [**FreeClock**][freeclock-url], un orologio smart open source composto da più repository:

| Progetto | Repository | Descrizione |
|---|---|---|
| 📟 **FreeClock ESP32** | [freeclock-esp32][esp32-url] | Firmware dell'orologio FreeClock a matrice MAX7219 |
| 📱 **FreeClock Mobile** | [freeclock-mobile][mobile-url] | App per associazione, configurazione e aggiornamenti |
| 🌐 **FreeClock Manager** | [freeclock-manager][manager-url] | Backend che fornisce frasi, indovinelli, news e firmware OTA |
| 🧱 **FreeClock 3D Print** | [FREECLOCK-model][model-url] | Guscio stampabile in 3D di FreeClock |

<div align="center">
<a href="https://www.matesemakers.it">
<img alt="MateseMakers" src="./gh-assets/MateseMakers_logo.png" width="250">
</a>
</div>

Il progetto FreeClock è ospitato e realizzato grazie a **[MateseMakers](https://www.matesemakers.it)**, associazione no profit con sede nel Matese (Alife, CE) che promuove la fabbricazione digitale, la progettazione condivisa e l'hardware e software open source.

## 🤝 Contribuire

I contributi sono benvenuti:

1. Fai un **fork** del repository
2. Crea un branch per la tua modifica (`git checkout -b feature/mia-modifica`)
3. Fai **commit** delle modifiche (`git commit -m 'Aggiunge la mia modifica'`)
4. Fai **push** del branch (`git push origin feature/mia-modifica`)
5. Apri una **Pull Request**

Per segnalare bug o proporre nuove funzioni, [apri una issue](https://github.com/luigirossidev/freeclock-oraquadra/issues).

## 📄 Licenza

Questo progetto segue la licenza del progetto originale Oraquadra 2: **Creative Commons Attribuzione – Non Commerciale 4.0 Internazionale (CC BY-NC 4.0)**.

Puoi condividerlo e modificarlo liberamente, citando l'autore originale (Davide Gatti / Survival Hacking) e senza scopi commerciali. Il testo completo è nel file [LICENSE.md](LICENSE.md).

🔗 https://creativecommons.org/licenses/by-nc/4.0/

## 🙏 Ringraziamenti

- **[Davide Gatti (Survival Hacking)](https://github.com/SurvivalHacking)**: per [Oraquadra 2][oraquadra-url], il progetto originale dell'orologio a parole su cui si basa questo firmware
- **[FastLED](https://github.com/FastLED/FastLED)**: per la libreria di controllo dei LED indirizzabili
- **[h2zero](https://github.com/h2zero)**: per [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino), lo stack BLE leggero ed efficiente per ESP32
- **[Benoît Blanchon](https://github.com/bblanchon)**: per [ArduinoJson](https://github.com/bblanchon/ArduinoJson)
- **[Rop Gonggrijp](https://github.com/ropg)**: per [ezTime](https://github.com/ropg/ezTime)

<!-- Link -->
[oraquadra-url]: https://github.com/SurvivalHacking/Oraquadra2
[freeclock-url]: https://github.com/Matese-Makers/FreeClock
[esp32-url]: https://github.com/luigirossidev/freeclock-esp32
[mobile-url]: https://github.com/luigirossidev/freeclock-mobile
[manager-url]: https://github.com/luigirossidev/freeclock-manager
[model-url]: https://github.com/Danzaywer/FREECLOCK-model
