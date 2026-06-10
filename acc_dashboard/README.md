# ACC Dashboard

Dashboard di telemetria per **Assetto Corsa Competizione** su LCD 16x2.
Ispirata a SimDisplay (fenegroni): ogni carattere è dato utile, nessuna riga
sprecata per la navigazione. I dati arrivano dal bridge Python
[`acc_bridge.py`](../python/acc_bridge.py) che legge la shared memory del gioco.

## Schermate (joystick Y per navigare)

| # | Schermata | Riga 1 | Riga 2 |
|---|---|---|---|
| 0 | INPUT | `THR:100  BRK:100` | `CLU:100  S:142` |
| 1 | DRIVE | `R:7892 G:3 S:148` | barra RPM `########--------` |
| 2 | LAP | `CUR  1:23.456` | `BST  1:22.987` |
| 3 | DELTA | `dT:-0.432  P:03` | indicatore `<<<\|` |
| 4 | TYR T | temp gomme FL/FR | temp gomme RL/RR |
| 5 | TYR P | pressioni FL/FR | pressioni RL/RR |
| 6 | BRK T | temp freni FL/FR | temp freni RL/RR |
| 7 | FUEL | `FUEL:42.5L  3lp` | `STINT   20:34` |
| 8 | SETUP | `ABS:3 TC:2 MAP:4` | `BrakeBias  54.1%` |
| 9 | WEATHER | `AIR:22 TRK:34C` | `GRIP:98%  YELLOW` |

Barra di 5 LED come shift light, con blink a 80 ms al limitatore.
**Fallback demo mode**: se non arrivano frame seriali per più di 1 s, la dashboard
genera dati simulati (throttle dal joystick X).

## Protocollo seriale

Frame ASCII terminato da `\n`, campi separati da `;` (115200 baud):

```
T75;B30;C0;R7892;G3;S148;LT83547;LL84102;BL82301;DT-432;P3;
FL42.5;FU3;TT88,91,86,85;TP27.4,27.6,27.2,27.3;
BT420,415,380,378;ABS3;TC2;MP4;BB54.1;FG0;AT22;RT34;GR98;ST1234;MR8500
```

## Avvio

```bash
# 1. Carica acc_dashboard.ino sulla UNO R3
# 2. Avvia ACC, poi il bridge:
cd ../python
pip install -r requirements.txt
python acc_bridge.py           # auto-detect porta COM, 30 Hz
```

## Pin

| Componente | Pin |
|---|---|
| LCD (RS, E, D4–D7) | 7, 8, 9, 10, 11, 12 |
| Joystick X / Y / SW | A0 (throttle demo) / A1 (navigazione) / A2 (INPUT_PULLUP) |
| LED barra | 2, 3, 4, 5, 6 |
