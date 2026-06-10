# Throttle Example

Sketch introduttivo: legge l'asse X del joystick come pedale del gas e mostra
la percentuale di throttle su LCD 16x2 con barra di 5 LED stile GT3.

## Funzionamento

- Lettura analogica su `A0` con deadzone (soglia 550) → throttle 0–100%
- Barra LED sequenziale: verde a 20%, gialli a 40% e 60%, rossi a 80% e 95% (limitatore)
- LCD: prima riga `THR: xx%`, seconda riga `!!! SHIFT UP !!!` sopra il 95%
- Boot screen "Ferrari Corse 296GT3"

## Pin

| Componente | Pin |
|---|---|
| LCD (RS, E, D4–D7) | 7, 8, 9, 10, 11, 12 |
| Joystick X | A0 |
| LED verde / gialli / rossi | 2 / 3, 4 / 5, 6 |

Nessuna dipendenza esterna oltre alla libreria `LiquidCrystal` inclusa nell'IDE.
