# CLAUDE.md

Guida per Claude Code su questo repository. Risponde in italiano (repo e utente sono in italiano).

## Cos'è

Collezione di progetti per **Elegoo / Arduino UNO R3** con LCD 16x2, joystick analogico
e barra di 5 LED. Due dashboard "live" (`multidashboard`, `acc_dashboard`) sono alimentate
da bridge **Python** che girano sul PC e inviano i dati via **seriale USB**.

## Struttura

| Cartella | Cosa fa | Dati |
|---|---|---|
| `throttle_example/` | Sketch base: throttle dal joystick + barra LED + SHIFT UP | stand-alone |
| `dashboard/` | Dashboard a 4 schermate (throttle, RPM, temp, lap timer) | dati **simulati** sul device |
| `multidashboard/` | Monitor risorse PC (CPU/RAM/GPU/disco/rete/batteria) | seriale ← `system_bridge.py` |
| `acc_dashboard/` | Dashboard telemetria Assetto Corsa Competizione, 10 schermate | seriale ← `acc_bridge.py` |
| `python/` | Bridge Python (leggono PC/ACC e scrivono sulla seriale) | — |

Ogni cartella ha un proprio `README.md`. Ogni `.ino` ha in testa la **PIN MAP** e il
**formato del frame seriale** in un commento di blocco — è la fonte di verità da leggere
prima di toccare il parsing.

## Hardware (pin map comune a tutti gli sketch)

| Componente | Pin |
|---|---|
| LCD RS, E, D4–D7 | 7, 8, 9, 10, 11, 12 (`LiquidCrystal lcd(7,8,9,10,11,12)`) |
| Joystick X / Y / SW | A0 / A1 / A2 (SW = `INPUT_PULLUP`) |
| LED verde, giallo1, giallo2, rosso1, rosso2 | 2, 3, 4, 5, 6 |

Joystick Y naviga le schermate; SW = azione contestuale / toggle auto-cycle.

## Build & upload

- **Scheda:** Arduino UNO → FQBN `arduino:avr:uno`. Libreria: `LiquidCrystal` (inclusa nel core AVR).
- **Baud:** `115200` (sketch e bridge devono coincidere).
- Arduino IDE: aprire il `.ino`, *Strumenti → Scheda = Arduino Uno*, *Porta = COMx*, poi Carica.
- Da CLI (è presente `arduino-cli`):
  ```bash
  arduino-cli compile --fqbn arduino:avr:uno multidashboard
  arduino-cli upload  --fqbn arduino:avr:uno -p COM3 multidashboard
  ```

## Bridge Python (`python/`)

```bash
cd python
pip install -r requirements.txt        # pyserial, psutil, GPUtil, pynvml
python system_bridge.py                # monitor PC → multidashboard (default 2 Hz)
python acc_bridge.py                   # telemetria ACC → acc_dashboard (default 30 Hz)
```
Flag utili (entrambi gli script): `--port COM5`, `--rate N`, `--dry-run` (stampa i frame
su stdout senza aprire la seriale, ottimo per testare il formato), `--list-ports`.
I bridge auto-rilevano la COM (descrizione contenente arduino/ch340/usb-serial; fallback:
unica porta presente) e sono resilienti (riaprono la porta se l'USB si scollega; `acc_bridge`
ritenta finché ACC non è avviato). Si chiudono puliti con Ctrl+C.

`coretemp_shared.py` (shared memory di CoreTemp) e i contatori PDH di Windows sono sorgenti
opzionali per temp/freq CPU in `system_bridge.py`, con fallback su `psutil`.

## Protocollo seriale = contratto critico

I due formati sono **diversi** e devono restare allineati tra `.ino` e bridge. Frame ASCII
terminato da `\n`, campi separati da `;`. Se cambi un campo da un lato, aggiornalo dall'altro
e anche nel commento in testa allo sketch.

- **multidashboard** — coppie `TAG:valore` (ordine in `TAG_ORDER` di `system_bridge.py`):
  ```
  CU:75;CT:65;CF:3600;PC:40,55,30,62;RU:60;RT:158;RR:320;GU:45;GT:72;GV:81;GA:163;DR:1024;DW:512;DV:C60,D08,E00,F01,G00;NI:2048;NO:512;TI:45123;TO:8210;BP:78;BR:165;BC:0
  ```
  `-1` = dato non disponibile. RAM/VRAM in decimi di GiB; disco/rete in KB/s (con smoothing EMA).
  `PC` = carico per-core (lista); `DV` = uso % per disco (`LETTERA`+`%`, sostituisce il vecchio `DD`
  che era solo C:); `DR`/`DW` = I/O disco aggregato; `TI`/`TO` = totale rx/tx in MB dal boot.

- **acc_dashboard** — campi `PREFISSOvalore` (26 campi, vedi `build_frame()` in `acc_bridge.py`):
  ```
  T75;B30;C0;R7892;G3;S148;LT83547;...;TT88,91,86,85;TP27.4,...;BT420,...;...;MR8500
  ```
  Nota la normalizzazione marcia: ACC usa `0=R,1=N,2..`; il frame invia `gear-1` → `-1=R,0=N,1..`.

## Gotcha (leggere prima di fare diagnosi su "non si connette")

- **Una sola app per volta sulla porta COM.** Se un bridge Python è in esecuzione tiene la
  COM aperta in esclusiva: l'Arduino IDE non riuscirà ad aprirla/trovarla. Fermare il bridge
  (Ctrl+C) prima di usare IDE/upload/Serial Monitor, e viceversa.
- **"Verifica" (✓) compila soltanto**, non apre la porta: funziona anche a scheda scollegata.
  La connessione si prova con Carica o vedendo la COM sotto *Strumenti → Porta*.
- Su questa macchina la scheda si presenta come **"Dispositivo seriale USB" (CDC generico,
  VID 04D8)**, quindi l'Arduino IDE **non auto-riconosce** il tipo scheda: selezionare a mano
  Arduino Uno + la COM giusta.

## Git

`.gitignore` esclude `python/__pycache__/`, `*.pyc` e `.claude/`. Branch principale: `main`.
