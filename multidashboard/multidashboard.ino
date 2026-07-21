/*
 * System Monitor Multi-Dashboard - Elegoo UNO R3
 * Mostra risorse PC (CPU, RAM, GPU, Disco, Rete, Batteria) in real-time.
 * Dati ricevuti via seriale dal bridge Python (system_bridge.py).
 *
 * Schermate: OVERVIEW, CPU, CPU CORES, CPU GRAPH, RAM, GPU, DISK, NETWORK
 *            + BATTERY (condizionale, solo se laptop).
 * Joystick Y = naviga schermate. Joystick X = (su DISK) cambia disco.
 * Pulsante   = toggle auto-cycle (4s).
 *
 * - PIN MAP -
 * LCD     RS=7 E=8 D4=9 D5=10 D6=11 D7=12
 * JOY X   A0   (su schermata DISK: scorre i dischi)
 * JOY Y   A1   (naviga schermate)
 * JOY SW  A2   (INPUT_PULLUP, toggle auto-cycle)
 * LED bar 2(V) 3(G1) 4(G2) 5(R1) 6(R2)   (R1/R2 lampeggiano su allarme temp)
 *
 * - PROTOCOLLO SERIALE -
 * Frame ASCII terminato \n, campi TAG:valore separati da ;
 * Esempio: CU:75;CT:65;CF:3600;PC:40,55,30,62;RU:60;RT:158;RR:320;
 *          GU:45;GT:72;GV:81;GA:163;
 *          DR:1024;DW:512;DV:C60,D08,E00,F01,G00;NI:2048;NO:512;TI:45123;TO:8210;
 *          BP:78;BR:165;BC:0
 *   PC = carico %% per-core (lista, max 16)
 *   DV = uso %% per disco fisso (LETTERA+%%, max 6) -- sostituisce il vecchio DD
 *   TI/TO = totale ricevuto/inviato in MB dal boot
 */

#include <LiquidCrystal.h>
#include <avr/pgmspace.h>

// -- Hardware --
LiquidCrystal lcd(7, 8, 9, 10, 11, 12);

const uint8_t JOY_X  = A0;
const uint8_t JOY_Y  = A1;
const uint8_t JOY_SW = A2;

const uint8_t LED_V  = 2;
const uint8_t LED_G1 = 3;
const uint8_t LED_G2 = 4;
const uint8_t LED_R1 = 5;
const uint8_t LED_R2 = 6;

// -- Soglie / timing --
const int JOY_UP = 380;
const int JOY_DN = 640;
const unsigned long NAV_COOL    = 400;
const unsigned long BTN_COOL    = 250;
const unsigned long LCD_RATE    = 150;
const unsigned long SERIAL_TO   = 3000;   // ms senza frame -> NO DATA
const unsigned long STALE_MS    = 1500;   // ms senza frame -> indicatore "dati vecchi"
const unsigned long AUTO_CYCLE  = 4000;
const unsigned long HEADER_MS   = 1000;   // header transitorio al cambio schermata
const unsigned long DISK_ROT    = 2500;   // ms auto-rotazione disco
const unsigned long DISK_HOLD   = 4000;   // ms di pausa auto-rotazione dopo input manuale
const int16_t TEMP_ALERT        = 85;     // gradi C -> LED rossi lampeggiano
const uint16_t BUF_SIZE = 256;

// -- Indici schermate --
enum {
  SCR_OVERVIEW, SCR_CPU, SCR_CORES, SCR_GRAPH,
  SCR_RAM, SCR_GPU, SCR_DISK, SCR_NET, SCR_BATT, SCR_COUNT
};

// -- Custom charset --
const uint8_t CS_BARS  = 0;   // barre orizzontali: livelli 1..5 (cella vuota = spazio)
const uint8_t CS_SPARK = 1;   // riempimento verticale 0..7 livelli  (slot 0..7)

// Glifi extra disponibili SOLO con CS_BARS (le barre usano i soli slot 1..5):
const uint8_t CH_DEG = 0;     // simbolo "grado"
const uint8_t CH_DN  = 6;     // freccia giu  (download)
const uint8_t CH_UP  = 7;     // freccia su   (upload / picco)

// -- Dati sistema --
struct SysMon {
  int16_t cpuPct, cpuTemp;
  int32_t cpuFreqMHz;
  int16_t ramPct, ramUsedGB, ramTotalGB;
  int16_t gpuPct, gpuTemp, gpuVramUsed, gpuVramTotal;
  int32_t diskReadKB, diskWriteKB;
  int32_t netInKB, netOutKB;
  int32_t netTotInMB, netTotOutMB;
  int16_t battPct, battRemMin, battCharging;
};
SysMon sys;

struct Disk { char letter; int8_t pct; };
Disk    disks[6];
uint8_t numDisks = 0;
uint8_t curDisk  = 0;

uint8_t coreLoad[16];
uint8_t numCores = 0;

uint8_t hist[16];        // storico CPU% per la sparkline (hist[15] = piu recente)

// peak-hold di sessione
int16_t pkCpu = 0, pkCpuTemp = 0, pkGpuTemp = 0;
int32_t pkNetKB = 0;

unsigned long lastFrameMs = 0;
uint8_t numScreens = SCR_BATT;   // diventa SCR_COUNT se arriva BP >= 0
uint8_t scr = 0;
bool scrChanged = true;
bool autoCycleOn = false;
bool heartbeatToggle = false;
uint8_t curCharset = 255;        // forza il primo caricamento
unsigned long lastNav = 0, lastBtn = 0, lastLCD = 0, lastAutoSw = 0;
unsigned long headerUntil = 0;
unsigned long lastDiskBtn = 0, lastDiskAuto = 0, diskManualAt = 0;

char rxBuf[BUF_SIZE];
uint16_t rxLen = 0;

// shadow per-cella: scrive sull'LCD solo le celle che cambiano (anti-flicker)
static uint8_t _cell[2][16];

// =====================================================================
// Bitmap dei glifi extra (caricati negli slot liberi quando e' attivo CS_BARS)
const byte GLYPH_DEG[8] PROGMEM = {0x0C,0x12,0x12,0x0C,0x00,0x00,0x00,0x00}; // grado
const byte GLYPH_DN[8]  PROGMEM = {0x04,0x04,0x04,0x04,0x1F,0x0E,0x04,0x00}; // freccia giu
const byte GLYPH_UP[8]  PROGMEM = {0x04,0x0E,0x1F,0x04,0x04,0x04,0x04,0x00}; // freccia su

void loadGlyph(uint8_t slot, const byte* srcP) {
  byte g[8];
  for (uint8_t i = 0; i < 8; i++) g[i] = pgm_read_byte(&srcP[i]);
  lcd.createChar(slot, g);
}

void useCharset(uint8_t set) {
  if (set == curCharset) return;
  curCharset = set;
  byte g[8];
  if (set == CS_BARS) {
    for (uint8_t k = 1; k <= 5; k++) {        // slot 0 libero -> glifo "grado"
      byte row = (byte)((0x1F << (5 - k)) & 0x1F);
      for (uint8_t r = 0; r < 8; r++) g[r] = row;
      lcd.createChar(k, g);
    }
    loadGlyph(CH_DEG, GLYPH_DEG);
    loadGlyph(CH_DN,  GLYPH_DN);
    loadGlyph(CH_UP,  GLYPH_UP);
  } else { // CS_SPARK: livello k -> k righe piene partendo dal basso
    for (uint8_t k = 0; k <= 7; k++) {
      for (uint8_t r = 0; r < 8; r++) g[r] = (r >= 8 - k) ? 0x1F : 0x00;
      lcd.createChar(k, g);
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_V,  OUTPUT); pinMode(LED_G1, OUTPUT);
  pinMode(LED_G2, OUTPUT); pinMode(LED_R1, OUTPUT);
  pinMode(LED_R2, OUTPUT); pinMode(JOY_SW, INPUT_PULLUP);

  lcd.begin(16, 2);
  useCharset(CS_BARS);

  // splash
  lcd.setCursor(0, 0); lcd.print(F(" SYSTEM MONITOR "));
  lcd.setCursor(0, 1); lcd.print(F(" CPU RAM GPU NET"));
  delay(1500);
  lcd.clear();

  memset(&sys, 0, sizeof(sys));
  sys.gpuPct = -1; sys.gpuTemp = -1;
  sys.cpuTemp = -1;
  sys.battPct = -1;
  memset(hist, 0, sizeof(hist));
}

void loop() {
  parseSerial();
  handleNav();
  handleButton();
  handleDiskNav();
  autoCycle();
  updateLEDs();

  unsigned long now = millis();
  if (scrChanged || now - lastLCD >= LCD_RATE) {
    if (scrChanged) {
      useCharset((scr == SCR_CORES || scr == SCR_GRAPH) ? CS_SPARK : CS_BARS);
      lcd.clear();
      clearShadow();
      scrChanged = false;
    }
    drawScreen(scr);
    lastLCD = now;
  }
}

// =====================================================================
bool isLive() { return millis() - lastFrameMs < SERIAL_TO; }

void clearShadow() {
  for (uint8_t r = 0; r < 2; r++)
    for (uint8_t c = 0; c < 16; c++) _cell[r][c] = ' ';
}

// scrive una cella solo se il contenuto e' cambiato
void putCh(uint8_t col, uint8_t row, uint8_t ch) {
  if (col >= 16) return;
  if (_cell[row][col] != ch) {
    lcd.setCursor(col, row);
    lcd.write(ch);
    _cell[row][col] = ch;
  }
}

// scrive `s` a partire da (col,row) riempiendo esattamente `width` celle (pad con spazi)
void putField(uint8_t col, uint8_t row, const char* s, uint8_t width) {
  bool ended = false;
  for (uint8_t i = 0; i < width; i++) {
    if (!ended && s[i] == '\0') ended = true;
    putCh(col + i, row, (uint8_t)(ended ? ' ' : s[i]));
  }
}

// barra orizzontale (charset CS_BARS): width celle a (col,row), riempita per pct 0-100
void drawBar(uint8_t col, uint8_t row, int16_t pct, uint8_t width) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  uint16_t total  = (uint16_t)width * 5;
  uint16_t filled = ((uint32_t)pct * total) / 100;
  for (uint8_t i = 0; i < width; i++) {
    int16_t cs = (int16_t)filled - (int16_t)i * 5;
    uint8_t ch = (cs <= 0) ? ' ' : (cs >= 5 ? 5 : (uint8_t)cs);   // vuoto = spazio (slot 0 e' il grado)
    putCh(col + i, row, ch);
  }
}

// formatta KB/s in max 6 char: "1024KB" o "1.5MB"
void fmtSpeed(char* out, int32_t kb) {
  if (kb < 0) kb = 0;
  if (kb < 1024) snprintf_P(out, 7, PSTR("%ldKB"), (long)kb);
  else {
    int32_t mb10 = (kb * 10) / 1024;
    snprintf_P(out, 7, PSTR("%ld.%ldMB"), (long)(mb10 / 10), (long)(mb10 % 10));
  }
}

// formatta minuti come "2h45m" o "45m"
void fmtMins(char* out, int16_t mins) {
  if (mins < 0) { strcpy_P(out, PSTR("--")); return; }
  if (mins >= 60) snprintf_P(out, 8, PSTR("%dh%02dm"), mins / 60, mins % 60);
  else            snprintf_P(out, 8, PSTR("%dm"), mins);
}

int16_t maxDiskPct() {
  int16_t m = 0;
  for (uint8_t i = 0; i < numDisks; i++) if (disks[i].pct > m) m = disks[i].pct;
  return m;
}

uint8_t sparkLevel(int16_t v) {
  if (v < 0) v = 0;
  long lvl = (long)v * 7 / 100;
  return (lvl > 7) ? 7 : (uint8_t)lvl;
}

// indicatore di stato a (15,0): heartbeat / spinner auto-cycle / "?" dati vecchi
void drawStatus() {
  char s = ' ';
  unsigned long age = millis() - lastFrameMs;
  if (!isLive())            s = ' ';
  else if (age >= STALE_MS) s = '?';
  else if (autoCycleOn)     { const char sp[] = {'|','/','-','\\'}; s = sp[(millis() / 200) & 3]; }
  else                      s = heartbeatToggle ? '*' : ' ';
  putCh(15, 0, (uint8_t)s);
}

void drawHeader(uint8_t n) {
  char buf[17];
  switch (n) {
    case SCR_OVERVIEW: strcpy_P(buf, PSTR("OVERVIEW"));  break;
    case SCR_CPU:      strcpy_P(buf, PSTR("CPU"));       break;
    case SCR_CORES:    strcpy_P(buf, PSTR("CPU CORES")); break;
    case SCR_GRAPH:    strcpy_P(buf, PSTR("CPU GRAPH")); break;
    case SCR_RAM:      strcpy_P(buf, PSTR("RAM"));       break;
    case SCR_GPU:      strcpy_P(buf, PSTR("GPU"));       break;
    case SCR_DISK:     strcpy_P(buf, PSTR("DISK"));      break;
    case SCR_NET:      strcpy_P(buf, PSTR("NETWORK"));   break;
    default:           strcpy_P(buf, PSTR("BATTERY"));   break;
  }
  putField(0, 0, buf, 15);
  char r1[17];
  snprintf_P(r1, 17, PSTR("   schermo %d/%d"), n + 1, numScreens);
  putField(0, 1, r1, 16);
}

// =====================================================================
void drawScreen(uint8_t n) {
  drawStatus();

  if (!isLive()) {
    char r0[17];
    snprintf_P(r0, 16, PSTR(" SYSTEM MONITOR"));
    putField(0, 0, r0, 15);
    snprintf_P(r0, 17, PSTR(" -- NO DATA --  "));
    putField(0, 1, r0, 16);
    return;
  }

  if (millis() < headerUntil) { drawHeader(n); return; }

  char r0[17], r1[17];

  switch (n) {
    case SCR_OVERVIEW: {
      snprintf_P(r0, 16, PSTR("CPU%3d%% RAM%3d%%"), sys.cpuPct, sys.ramPct);
      putField(0, 0, r0, 15);
      int16_t dsk = maxDiskPct();
      if (sys.gpuPct < 0) snprintf_P(r1, 17, PSTR("GPU --  DSK%3d%% "), dsk);
      else                snprintf_P(r1, 17, PSTR("GPU%3d%% DSK%3d%% "), sys.gpuPct, dsk);
      putField(0, 1, r1, 16);
      break;
    }
    case SCR_CPU: {
      snprintf_P(r0, 9, PSTR("CPU %3d%%"), sys.cpuPct);
      putField(0, 0, r0, 8);
      drawBar(8, 0, sys.cpuPct, 7);

      char freq[8];
      if (sys.cpuFreqMHz >= 1000) {
        int32_t f10 = sys.cpuFreqMHz / 100;
        snprintf_P(freq, 8, PSTR("%ld.%ldGHz"), (long)(f10 / 10), (long)(f10 % 10));
      } else {
        snprintf_P(freq, 8, PSTR("%ldMHz"), (long)sys.cpuFreqMHz);
      }
      // riga 1:  <freq>  <temp>'gradi'C   ^<picco di sessione>
      uint8_t L;
      if (sys.cpuTemp < 0) {
        snprintf_P(r1, 17, PSTR("%-6s --"), freq);
        L = strlen(r1);
        putField(0, 1, r1, L);
        putCh(L, 1, CH_DEG);
        putField(L + 1, 1, "C", (uint8_t)(16 - L - 1));
      } else {
        snprintf_P(r1, 17, PSTR("%-6s %2d"), freq, sys.cpuTemp);
        L = strlen(r1);
        putField(0, 1, r1, L);
        putCh(L, 1, CH_DEG);                                  // grado
        putField(L + 1, 1, "C ", 2);
        putCh(L + 3, 1, CH_UP);                               // ^ = picco di sessione
        snprintf_P(r1, 17, PSTR("%2d"), pkCpuTemp);
        putField(L + 4, 1, r1, (uint8_t)(16 - (L + 4)));
      }
      break;
    }
    case SCR_CORES: {
      snprintf_P(r0, 16, PSTR("CORES %2d   %3d%%"), numCores, sys.cpuPct);
      putField(0, 0, r0, 15);
      for (uint8_t i = 0; i < 16; i++)
        putCh(i, 1, (i < numCores) ? sparkLevel(coreLoad[i]) : 0);
      break;
    }
    case SCR_GRAPH: {
      snprintf_P(r0, 16, PSTR("CPU GRAPH %3d%%"), sys.cpuPct);
      putField(0, 0, r0, 15);
      for (uint8_t i = 0; i < 16; i++) putCh(i, 1, sparkLevel(hist[i]));
      break;
    }
    case SCR_RAM: {
      snprintf_P(r0, 16, PSTR("RAM %2d.%d/%2d.%dGB"),
                 sys.ramUsedGB / 10, sys.ramUsedGB % 10,
                 sys.ramTotalGB / 10, sys.ramTotalGB % 10);
      putField(0, 0, r0, 15);
      snprintf_P(r1, 6, PSTR("%3d%%"), sys.ramPct);
      putField(0, 1, r1, 5);
      drawBar(5, 1, sys.ramPct, 11);
      break;
    }
    case SCR_GPU: {
      if (sys.gpuPct < 0) {
        snprintf_P(r0, 16, PSTR("GPU: NOT FOUND"));
        putField(0, 0, r0, 15);
        putField(0, 1, "", 16);
      } else {
        snprintf_P(r0, 9, PSTR("GPU %3d%%"), sys.gpuPct);
        putField(0, 0, r0, 8);
        drawBar(8, 0, sys.gpuPct, 7);
        // riga 1: VRAM usata/totale + temperatura attuale
        if (sys.gpuTemp < 0) {
          snprintf_P(r1, 17, PSTR("VRAM %d.%d/%d.%dG"),
                     sys.gpuVramUsed / 10, sys.gpuVramUsed % 10,
                     sys.gpuVramTotal / 10, sys.gpuVramTotal % 10);
          putField(0, 1, r1, 16);
        } else {
          snprintf_P(r1, 17, PSTR("V%d.%d/%dG %2d"),
                     sys.gpuVramUsed / 10, sys.gpuVramUsed % 10,
                     sys.gpuVramTotal / 10, sys.gpuTemp);
          uint8_t L = strlen(r1);
          putField(0, 1, r1, L);
          putCh(L, 1, CH_DEG);                                // grado
          putField(L + 1, 1, "C", (uint8_t)(16 - L - 1));
        }
      }
      break;
    }
    case SCR_DISK: {
      char rs[7], ws[7];
      fmtSpeed(rs, sys.diskReadKB);
      fmtSpeed(ws, sys.diskWriteKB);
      snprintf_P(r0, 16, PSTR("R%-6s W%-6s"), rs, ws);
      putField(0, 0, r0, 15);
      if (numDisks == 0) {
        snprintf_P(r1, 17, PSTR(" -- no disks --"));
        putField(0, 1, r1, 16);
      } else {
        snprintf_P(r1, 7, PSTR("%c %3d%%"), disks[curDisk].letter, disks[curDisk].pct);
        putField(0, 1, r1, 6);
        drawBar(6, 1, disks[curDisk].pct, 9);
        putCh(15, 1, (uint8_t)('1' + curDisk));
      }
      break;
    }
    case SCR_NET: {
      char inr[7], outr[7];
      fmtSpeed(inr, sys.netInKB);
      fmtSpeed(outr, sys.netOutKB);
      // riga 0 = download (freccia giu), riga 1 = upload (freccia su); a destra il totale in GB
      putCh(0, 0, CH_DN);
      snprintf_P(r0, 16, PSTR("%-7s%4ldG"), inr, (long)(sys.netTotInMB / 1024));
      putField(1, 0, r0, 14);
      putCh(0, 1, CH_UP);
      snprintf_P(r1, 17, PSTR("%-7s%4ldG"), outr, (long)(sys.netTotOutMB / 1024));
      putField(1, 1, r1, 15);
      break;
    }
    case SCR_BATT: {
      snprintf_P(r0, 9, PSTR("BAT %3d%%"), sys.battPct);
      putField(0, 0, r0, 8);
      drawBar(8, 0, sys.battPct, 7);
      char tm[8];
      fmtMins(tm, sys.battRemMin);
      snprintf_P(r1, 17, PSTR("%-8s   AC:%c"), tm, sys.battCharging ? 'Y' : 'N');
      putField(0, 1, r1, 16);
      break;
    }
  }
}

// =====================================================================
// LED bar segue la metrica dello schermo corrente; R1/R2 lampeggiano su allarme temp
void updateLEDs() {
  if (!isLive()) {
    digitalWrite(LED_V, LOW);  digitalWrite(LED_G1, LOW);
    digitalWrite(LED_G2, LOW); digitalWrite(LED_R1, LOW);
    digitalWrite(LED_R2, LOW);
    return;
  }
  int16_t p = 0;
  switch (scr) {
    case SCR_OVERVIEW: {
      p = sys.cpuPct;
      if (sys.ramPct > p) p = sys.ramPct;
      if (sys.gpuPct > p) p = sys.gpuPct;
      break;
    }
    case SCR_CPU: case SCR_CORES: case SCR_GRAPH: p = sys.cpuPct; break;
    case SCR_RAM: p = sys.ramPct; break;
    case SCR_GPU: p = sys.gpuPct < 0 ? 0 : sys.gpuPct; break;
    case SCR_DISK: p = numDisks ? disks[curDisk].pct : 0; break;
    case SCR_NET: {
      int32_t mx = sys.netInKB > sys.netOutKB ? sys.netInKB : sys.netOutKB;
      int32_t scale = pkNetKB > 256 ? pkNetKB : 256;   // auto-scala sul picco di sessione
      p = (int16_t)((mx * 100) / scale);
      if (p > 100) p = 100;
      break;
    }
    case SCR_BATT: p = sys.battPct < 0 ? 0 : sys.battPct; break;
  }
  digitalWrite(LED_V,  p > 20);
  digitalWrite(LED_G1, p > 40);
  digitalWrite(LED_G2, p > 60);

  bool alert = (sys.cpuTemp >= TEMP_ALERT) || (sys.gpuTemp >= TEMP_ALERT);
  if (alert) {
    bool b = (millis() / 200) & 1;
    digitalWrite(LED_R1, b); digitalWrite(LED_R2, b);
  } else {
    digitalWrite(LED_R1, p > 80); digitalWrite(LED_R2, p > 95);
  }
}

// =====================================================================
void handleNav() {
  unsigned long now = millis();
  if (now - lastNav < NAV_COOL) return;
  int y = analogRead(JOY_Y);
  if (y < JOY_UP) {
    scr = (scr == 0) ? (numScreens - 1) : (scr - 1);
    scrChanged = true; lastNav = now; headerUntil = now + HEADER_MS;
  } else if (y > JOY_DN) {
    scr = (scr + 1) % numScreens;
    scrChanged = true; lastNav = now; headerUntil = now + HEADER_MS;
  }
}

// joystick X: scorre i dischi nella schermata DISK; auto-rotazione se nessun input
void handleDiskNav() {
  if (scr != SCR_DISK || numDisks == 0) return;
  unsigned long now = millis();
  int x = analogRead(JOY_X);
  if (now - lastDiskBtn >= 300) {
    if (x < JOY_UP) {
      curDisk = (curDisk == 0) ? (numDisks - 1) : (curDisk - 1);
      lastDiskBtn = now; diskManualAt = now;
    } else if (x > JOY_DN) {
      curDisk = (curDisk + 1) % numDisks;
      lastDiskBtn = now; diskManualAt = now;
    }
  }
  if (now - diskManualAt >= DISK_HOLD && now - lastDiskAuto >= DISK_ROT) {
    curDisk = (curDisk + 1) % numDisks;
    lastDiskAuto = now;
  }
}

void handleButton() {
  unsigned long now = millis();
  if (now - lastBtn < BTN_COOL) return;
  if (digitalRead(JOY_SW) == LOW) {
    autoCycleOn = !autoCycleOn;
    lastBtn = now;
    lastAutoSw = now;
  }
}

void autoCycle() {
  if (!autoCycleOn) return;
  unsigned long now = millis();
  if (now - lastAutoSw >= AUTO_CYCLE) {
    scr = (scr + 1) % numScreens;
    scrChanged = true;
    lastAutoSw = now;
    headerUntil = now + HEADER_MS;
  }
}

// =====================================================================
void parseSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (rxLen > 0) {
        rxBuf[rxLen] = '\0';
        parseFrame(rxBuf);
        rxLen = 0;
      }
    } else if (rxLen < BUF_SIZE - 1) {
      rxBuf[rxLen++] = c;
    } else {
      rxLen = 0; // overflow -> scarta
    }
  }
}

// valida e applica un frame; ignora token malformati (#10 robustezza)
void parseFrame(char* line) {
  // un frame valido contiene almeno un ':' -> altrimenti scarta
  if (strchr(line, ':') == NULL) return;

  char* tok = line;
  while (*tok) {
    char* end = strchr(tok, ';');
    if (end) *end = '\0';
    char* colon = strchr(tok, ':');
    if (colon && colon != tok) {     // tag non vuoto
      *colon = '\0';
      applyTag(tok, colon + 1);
    }
    if (!end) break;
    tok = end + 1;
  }

  lastFrameMs = millis();
  heartbeatToggle = !heartbeatToggle;

  // storico CPU per la sparkline
  for (uint8_t i = 0; i < 15; i++) hist[i] = hist[i + 1];
  hist[15] = (uint8_t)(sys.cpuPct < 0 ? 0 : sys.cpuPct);

  // peak-hold di sessione
  if (sys.cpuPct  > pkCpu)     pkCpu     = sys.cpuPct;
  if (sys.cpuTemp > pkCpuTemp) pkCpuTemp = sys.cpuTemp;
  if (sys.gpuTemp > pkGpuTemp) pkGpuTemp = sys.gpuTemp;
  int32_t mxnet = sys.netInKB > sys.netOutKB ? sys.netInKB : sys.netOutKB;
  if (mxnet > pkNetKB) pkNetKB = mxnet;
}

void parseDisks(const char* v) {
  numDisks = 0;
  const char* p = v;
  while (*p && numDisks < 6) {
    char letter = *p++;
    int pct = 0;
    while (*p >= '0' && *p <= '9') { pct = pct * 10 + (*p - '0'); p++; }
    disks[numDisks].letter = letter;
    disks[numDisks].pct    = (int8_t)(pct > 100 ? 100 : pct);
    numDisks++;
    if (*p == ',') p++; else break;
  }
  if (curDisk >= numDisks) curDisk = 0;
}

void parseCores(const char* v) {
  numCores = 0;
  const char* p = v;
  while (*p && numCores < 16) {
    int load = 0;
    while (*p >= '0' && *p <= '9') { load = load * 10 + (*p - '0'); p++; }
    coreLoad[numCores++] = (uint8_t)(load > 100 ? 100 : load);
    if (*p == ',') p++; else break;
  }
}

void applyTag(const char* tag, const char* val) {
  if      (!strcmp(tag, "CU")) sys.cpuPct       = (int16_t)atoi(val);
  else if (!strcmp(tag, "CT")) sys.cpuTemp      = (int16_t)atoi(val);
  else if (!strcmp(tag, "CF")) sys.cpuFreqMHz   = atol(val);
  else if (!strcmp(tag, "PC")) parseCores(val);
  else if (!strcmp(tag, "RU")) sys.ramPct       = (int16_t)atoi(val);
  else if (!strcmp(tag, "RT")) sys.ramUsedGB    = (int16_t)atoi(val);
  else if (!strcmp(tag, "RR")) sys.ramTotalGB   = (int16_t)atoi(val);
  else if (!strcmp(tag, "GU")) sys.gpuPct       = (int16_t)atoi(val);
  else if (!strcmp(tag, "GT")) sys.gpuTemp      = (int16_t)atoi(val);
  else if (!strcmp(tag, "GV")) sys.gpuVramUsed  = (int16_t)atoi(val);
  else if (!strcmp(tag, "GA")) sys.gpuVramTotal = (int16_t)atoi(val);
  else if (!strcmp(tag, "DR")) sys.diskReadKB   = atol(val);
  else if (!strcmp(tag, "DW")) sys.diskWriteKB  = atol(val);
  else if (!strcmp(tag, "DV")) parseDisks(val);
  else if (!strcmp(tag, "NI")) sys.netInKB      = atol(val);
  else if (!strcmp(tag, "NO")) sys.netOutKB     = atol(val);
  else if (!strcmp(tag, "TI")) sys.netTotInMB   = atol(val);
  else if (!strcmp(tag, "TO")) sys.netTotOutMB  = atol(val);
  else if (!strcmp(tag, "BP")) {
    sys.battPct = (int16_t)atoi(val);
    if (sys.battPct >= 0 && numScreens < SCR_COUNT) numScreens = SCR_COUNT;
  }
  else if (!strcmp(tag, "BR")) sys.battRemMin   = (int16_t)atoi(val);
  else if (!strcmp(tag, "BC")) sys.battCharging = (int16_t)atoi(val);
}
