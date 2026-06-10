# System Monitor Multi-Dashboard

Mostra le risorse del PC (CPU, RAM, GPU, disco, rete, batteria) in tempo reale su
LCD 16x2. I dati arrivano via seriale USB dal bridge Python
[`system_bridge.py`](../python/system_bridge.py).

## Schermate

6 schermate fisse + 1 condizionale (batteria, mostrata solo su laptop):
CPU, RAM, GPU, disco, rete, riepilogo, batteria.

## Controlli

- **Joystick Y** → navigazione manuale tra le schermate
- **Pulsante SW** → toggle auto-cycle (cambio schermata automatico ogni 4 s)
- Timeout seriale 3 s: se non arrivano frame, la dashboard lo segnala

## Protocollo seriale

Frame ASCII terminato da `\n`, coppie `TAG:valore` separate da `;` (115200 baud):

```
CU:75;CT:65;CF:3600;RU:60;RT:158;RR:320;GU:45;GT:72;GV:81;GA:163;
DR:1024;DW:512;DD:80;NI:2048;NO:512;BP:78;BR:165;BC:0
```

| Tag | Significato | Tag | Significato |
|---|---|---|---|
| CU/CT/CF | CPU % / temp / freq MHz | DR/DW/DD | Disco read/write KB/s, uso % |
| RU/RT/RR | RAM % / usata / totale | NI/NO | Rete in/out KB/s |
| GU/GT/GV/GA | GPU % / temp / VRAM usata / totale | BP/BR/BC | Batteria % / minuti / in carica |

## Avvio

```bash
# 1. Carica multidashboard.ino sulla UNO R3
# 2. Avvia il bridge:
cd ../python
pip install -r requirements.txt
python system_bridge.py        # auto-detect porta COM, 2 Hz
```

## Pin

| Componente | Pin |
|---|---|
| LCD (RS, E, D4–D7) | 7, 8, 9, 10, 11, 12 |
| Joystick Y / SW | A1 / A2 (INPUT_PULLUP) |
| LED barra | 2, 3, 4, 5, 6 |
