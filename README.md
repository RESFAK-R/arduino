# Arduino Dashboard Projects

Collezione di progetti per **Elegoo UNO R3** con LCD 16x2, joystick analogico e barra di 5 LED.
Si parte da un semplice indicatore di throttle e si arriva a una dashboard di telemetria
completa per **Assetto Corsa Competizione** e a un monitor di risorse del PC in tempo reale.

## Progetti

| Cartella | Descrizione |
|---|---|
| [`throttle_example/`](throttle_example/) | Sketch base: throttle dal joystick, barra LED stile GT3 e avviso SHIFT UP |
| [`dashboard/`](dashboard/) | Dashboard multi-schermata (4 schermate) con dati simulati: throttle, RPM, temperatura, lap timer |
| [`multidashboard/`](multidashboard/) | Monitor risorse PC (CPU, RAM, GPU, disco, rete, batteria) alimentato dal bridge Python |
| [`acc_dashboard/`](acc_dashboard/) | Dashboard telemetria ACC a 10 schermate, alimentata dalla shared memory del gioco |
| [`python/`](python/) | Bridge Python: leggono ACC / statistiche di sistema e inviano i frame via seriale USB |

## Hardware

- Elegoo / Arduino UNO R3
- LCD 16x2 (interfaccia parallela 4 bit, libreria `LiquidCrystal`)
- Modulo joystick analogico (X, Y, pulsante SW)
- 5 LED: 1 verde, 2 gialli, 2 rossi (barra throttle/shift)
- Resistenze per i LED e potenziometro per il contrasto LCD

### Pin map comune

| Componente | Pin |
|---|---|
| LCD RS, E, D4–D7 | 7, 8, 9, 10, 11, 12 |
| Joystick X | A0 |
| Joystick Y | A1 |
| Joystick SW | A2 (INPUT_PULLUP) |
| LED verde, giallo1, giallo2, rosso1, rosso2 | 2, 3, 4, 5, 6 |

## Quick start

1. Apri lo sketch desiderato nell'Arduino IDE e caricalo sulla UNO R3.
2. Per `multidashboard` e `acc_dashboard` serve il bridge Python corrispondente:

```bash
cd python
pip install -r requirements.txt

# Monitor di sistema (per multidashboard)
python system_bridge.py

# Telemetria ACC (per acc_dashboard, con ACC in esecuzione)
python acc_bridge.py
```

I bridge rilevano automaticamente la porta COM dell'Arduino (baud rate **115200**) e
sono resilienti: ritentano se ACC non è in esecuzione e riaprono la porta se l'USB
viene scollegata.
