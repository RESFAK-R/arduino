# Ferrari Corse 296 GT3 — Multi-Screen Dashboard

Dashboard a 4 schermate con dati simulati, navigabile con il joystick.
Evoluzione di [`throttle_example`](../throttle_example/) con navigazione e lap timer.

## Schermate

| # | Schermata | Contenuto |
|---|---|---|
| 1/4 | THR | Throttle % + barra LED + avviso SHIFT |
| 2/4 | RPM | RPM simulati (mappati dal throttle) |
| 3/4 | TEMP | Temperatura motore simulata |
| 4/4 | LAP | Lap timer (start/stop/reset con pulsante SW) |

## Controlli

- **Joystick Y su/giù** → schermata precedente/successiva (cooldown 400 ms)
- **Pulsante SW** → azione contestuale (solo su LAP: start/stop/reset)
- **Joystick X** → throttle (deadzone 550)

## Pin

| Componente | Pin |
|---|---|
| LCD (RS, E, D4–D7) | 7, 8, 9, 10, 11, 12 |
| Joystick X / Y / SW | A0 / A1 / A2 (INPUT_PULLUP) |
| LED barra throttle | 2, 3, 4, 5, 6 |
