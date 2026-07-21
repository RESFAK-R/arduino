# System Monitor Multi-Dashboard

Mostra le risorse del PC (CPU, RAM, GPU, disco, rete, batteria) in tempo reale su
LCD 16x2. I dati arrivano via seriale USB dal bridge Python
[`system_bridge.py`](../python/system_bridge.py).

## Schermate

8 schermate fisse + 1 condizionale (batteria, mostrata solo su laptop):
OVERVIEW, CPU, CPU CORES (carico per-core), CPU GRAPH (sparkline storico),
RAM, GPU, DISK (tutti i dischi, a rotazione), NETWORK, batteria.

Al cambio schermata compare per ~1 s un header con nome e posizione (`n/N`).
In alto a destra un indicatore mostra lo stato: `*` heartbeat dati live,
spinner `|/-\` quando l'auto-cycle è attivo, `?` se i dati sono vecchi.

**Legenda simboli sul display** (glifi custom dell'LCD):

- `▼` / `▲` (schermata NETWORK) = velocità di **download** / **upload**; il numero
  con la `G` a destra è il totale ricevuto/inviato dal boot, in GB.
- `°C` = temperatura. Accanto alla temperatura CPU, `▲nn` indica il **picco** di
  sessione (es. `65°C ▲87`). Su GPU la riga 1 mostra VRAM usata/totale + temperatura.
- Le barre orizzontali riempiono la cella in proporzione alla percentuale.

## Controlli

- **Joystick Y** → navigazione manuale tra le schermate
- **Joystick X** → sulla schermata DISK, scorre i dischi (altrimenti ruotano da soli)
- **Pulsante SW** → toggle auto-cycle (cambio schermata automatico ogni 4 s)
- Timeout seriale 3 s: se non arrivano frame, la dashboard mostra `NO DATA`
- I due LED rossi **lampeggiano** se la temperatura CPU o GPU supera 85 °C

## Protocollo seriale

Frame ASCII terminato da `\n`, coppie `TAG:valore` separate da `;` (115200 baud):

```
CU:75;CT:65;CF:3600;PC:40,55,30,62;RU:60;RT:158;RR:320;GU:45;GT:72;GV:81;GA:163;
DR:1024;DW:512;DV:C60,D08,E00,F01,G00;NI:2048;NO:512;TI:45123;TO:8210;BP:78;BR:165;BC:0
```

| Tag | Significato | Tag | Significato |
|---|---|---|---|
| CU/CT/CF | CPU % / temp / freq MHz | DR/DW | Disco read/write KB/s (aggregato) |
| PC | carico % per-core (lista, max 16) | DV | uso % per disco (`LETTERA`+`%`, max 6) |
| RU/RT/RR | RAM % / usata / totale | NI/NO | Rete in/out KB/s |
| GU/GT/GV/GA | GPU % / temp / VRAM usata / totale | TI/TO | Totale ricevuto/inviato MB (dal boot) |
| BP/BR/BC | Batteria % / minuti / in carica | | |

> Nota: `DV` sostituisce il vecchio `DD` (uso del solo C:). Valori `-1` = non disponibile.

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
