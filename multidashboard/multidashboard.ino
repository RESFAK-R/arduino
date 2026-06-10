/*
 * System Monitor Multi-Dashboard - Elegoo UNO R3
 * Mostra risorse PC (CPU, RAM, GPU, Disco, Rete, Batteria) in real-time.
 * Dati ricevuti via seriale dal bridge Python (system_bridge.py).
 *
 * 6 schermate fisse + 1 condizionale (batteria, solo se laptop).
 * Joystick Y = naviga manualmente. Pulsante = toggle auto-cycle (4s).
 *
 * - PIN MAP -
 * LCD     RS=7 E=8 D4=9 D5=10 D6=11 D7=12
 * JOY X   A0   (non usato)
 * JOY Y   A1   (naviga schermate)
 * JOY SW  A2   (INPUT_PULLUP, toggle auto-cycle)
 * LED bar 2(V) 3(G1) 4(G2) 5(R1) 6(R2)
 *
 * - PROTOCOLLO SERIALE -
 * Frame ASCII terminato \n, campi TAG:valore separati da ;
 * Esempio: CU:75;CT:65;CF:3600;RU:60;RT:158;RR:320;
 *          GU:45;GT:72;GV:81;GA:163;
 *          DR:1024;DW:512;DD:80;NI:2048;NO:512;
 *          BP:78;BR:165;BC:0
 */

#include <LiquidCrystal.h>

// -- Hardware --
LiquidCrystal lcd(7, 8, 9, 10, 11, 12);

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
const unsigned long SERIAL_TO   = 3000;
const unsigned long AUTO_CYCLE  = 4000;
const uint16_t BUF_SIZE = 256;

// -- Dati sistema --
struct SysMon {
  int16_t cpuPct, cpuTemp;
  int32_t cpuFreqMHz;
  int16_t ramPct, ramUsedGB, ramTotalGB;
  int16_t gpuPct, gpuTemp, gpuVramUsed, gpuVramTotal;
  int32_t diskReadKB, diskWriteKB;
  int16_t diskPct;
  int32_t netInKB, netOutKB;
  int16_t battPct, battRemMin, battCharging;
};

SysMon sys;
unsigned long lastFrameMs = 0;
uint8_t numScreens = 6;          // diventa 7 se BP >= 0
uint8_t scr = 0;
bool scrChanged = true;
bool autoCycleOn = false;
bool heartbeatToggle = false;
unsigned long lastNav = 0, lastBtn = 0, lastLCD = 0, lastAutoSw = 0;

char rxBuf[BUF_SIZE];
uint16_t rxLen = 0;

static char _row[2][17];

// -- Custom char: 6 livelli di riempimento orizzontale (0..5 colonne piene) --
byte BAR0[8] = {0,0,0,0,0,0,0,0};
byte BAR1[8] = {0x10,0x10,0x10,0x10,0x10,0x10,0x10,0x10};
byte BAR2[8] = {0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x18};
byte BAR3[8] = {0x1C,0x1C,0x1C,0x1C,0x1C,0x1C,0x1C,0x1C};
byte BAR4[8] = {0x1E,0x1E,0x1E,0x1E,0x1E,0x1E,0x1E,0x1E};
byte BAR5[8] = {0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F};

// =====================================================================
void setup() {
  Serial.begin(115200);
  pinMode(LED_V,  OUTPUT); pinMode(LED_G1, OUTPUT);
  pinMode(LED_G2, OUTPUT); pinMode(LED_R1, OUTPUT);
  pinMode(LED_R2, OUTPUT); pinMode(JOY_SW, INPUT_PULLUP);

  lcd.begin(16, 2);
  lcd.createChar(0, BAR0); lcd.createChar(1, BAR1);
  lcd.createChar(2, BAR2); lcd.createChar(3, BAR3);
  lcd.createChar(4, BAR4); lcd.createChar(5, BAR5);

  // splash
  lcd.setCursor(0, 0); lcd.print(F(" SYSTEM MONITOR "));
  lcd.setCursor(0, 1); lcd.print(F(" CPU RAM GPU NET"));
  delay(1500);
  lcd.clear();

  memset(&sys, 0, sizeof(sys));
  sys.gpuPct = -1; sys.gpuTemp = -1;
  sys.cpuTemp = -1;
  sys.battPct = -1;
}

void loop() {
  parseSerial();
  handleNav();
  handleButton();
  autoCycle();
  updateLEDs();

  unsigned long now = millis();
  if (scrChanged || now - lastLCD >= LCD_RATE) {
    if (scrChanged) {
      lcd.clear();
      memset(_row, 0, sizeof(_row));
      scrChanged = false;
    }
    drawScreen(scr);
    lastLCD = now;
  }
}

// =====================================================================
bool isLive() { return millis() - lastFrameMs < SERIAL_TO; }

// pad e flush riga su LCD solo se cambiata (anti-flicker)
void writeRow(uint8_t row, const char* s) {
  char buf[17];
  uint8_t i = 0;
  while (i < 16 && s[i]) { buf[i] = s[i]; i++; }
  while (i < 16) { buf[i++] = ' '; }
  buf[16] = '\0';
  if (memcmp(_row[row], buf, 17) != 0) {
    lcd.setCursor(0, row);
    for (uint8_t j = 0; j < 16; j++) lcd.write(buf[j]);
    memcpy(_row[row], buf, 17);
  }
}

void rows(const char* r0, const char* r1) {
  writeRow(0, r0);
  writeRow(1, r1);
}

// disegna barra di `width` celle a partire da (col, row), riempita per `pct` (0-100)
// usa custom char 0..5. Bypass del shadow buffer: scrive direttamente.
void drawBar(uint8_t col, uint8_t row, int16_t pct, uint8_t width) {
  if (pct < 0) pct = 0; if (pct > 100) pct = 100;
  // 5 step per cella, totale 5*width step
  uint16_t totalSteps = (uint16_t)width * 5;
  uint16_t filledSteps = ((uint32_t)pct * totalSteps) / 100;
  lcd.setCursor(col, row);
  for (uint8_t i = 0; i < width; i++) {
    int16_t cellSteps = filledSteps - (uint16_t)i * 5;
    uint8_t ch;
    if (cellSteps <= 0) ch = 0;
    else if (cellSteps >= 5) ch = 5;
    else ch = (uint8_t)cellSteps;
    lcd.write(ch);
  }
  // invalida shadow su questa riga (caratteri custom non sono ASCII)
  _row[row][0] = '\0';
}

// formatta KB/s in 7 char: "1024KB " o "1.5MB  "
void fmtSpeed(char* out, int32_t kb) {
  if (kb < 0) kb = 0;
  if (kb < 1024) {
    snprintf(out, 8, "%4ldKB", (long)kb);
  } else {
    int32_t mb10 = (kb * 10) / 1024;
    snprintf(out, 8, "%ld.%ldMB", (long)(mb10 / 10), (long)(mb10 % 10));
  }
}

// formatta minuti come "2h45m" o "45m  "
void fmtMins(char* out, int16_t mins) {
  if (mins < 0) { strcpy(out, "  -- "); return; }
  if (mins >= 60) {
    snprintf(out, 8, "%dh%02dm", mins / 60, mins % 60);
  } else {
    snprintf(out, 8, "%dm   ", mins);
  }
}

// =====================================================================
void drawScreen(uint8_t n) {
  if (!isLive()) {
    rows(" SYSTEM MONITOR ", "  -- NO DATA -- ");
    return;
  }

  char r0[17], r1[17];

  switch (n) {
    case 0: { // OVERVIEW: 4 mini-bar
      // Riga 0: "CPU" + bar(3) + "%nn" + " RAM%nn"  + heartbeat
      // Compromesso layout: testo numerico + barra per CPU/RAM
      char hb = heartbeatToggle ? '*' : ' ';
      snprintf(r0, 17, "CPU%3d%% RAM%3d%%%c", sys.cpuPct, sys.ramPct, hb);
      if (sys.gpuPct < 0)
        snprintf(r1, 17, "GPU N/A   DSK%3d%%", sys.diskPct);
      else
        snprintf(r1, 17, "GPU%3d%% DSK%3d%%", sys.gpuPct, sys.diskPct);
      rows(r0, r1);
      break;
    }
    case 1: { // CPU: % + barra + freq/temp
      snprintf(r0, 17, "CPU %3d%%", sys.cpuPct);
      writeRow(0, r0);
      drawBar(8, 0, sys.cpuPct, 8);

      char freq[8];
      if (sys.cpuFreqMHz >= 1000) {
        int32_t f10 = sys.cpuFreqMHz / 100;
        snprintf(freq, 8, "%ld.%ldGHz", (long)(f10/10), (long)(f10%10));
      } else {
        snprintf(freq, 8, "%ldMHz", (long)sys.cpuFreqMHz);
      }
      if (sys.cpuTemp < 0)
        snprintf(r1, 17, "%-8s  T:N/A", freq);
      else
        snprintf(r1, 17, "%-8s  T:%2dC", freq, sys.cpuTemp);
      writeRow(1, r1);
      break;
    }
    case 2: { // RAM
      snprintf(r0, 17, "RAM %2d.%d/%2d.%dGB",
               sys.ramUsedGB / 10, sys.ramUsedGB % 10,
               sys.ramTotalGB / 10, sys.ramTotalGB % 10);
      writeRow(0, r0);

      snprintf(r1, 17, "%3d%% ", sys.ramPct);
      writeRow(1, r1);
      drawBar(5, 1, sys.ramPct, 11);
      break;
    }
    case 3: { // GPU
      if (sys.gpuPct < 0) {
        rows("GPU: NOT FOUND  ", "                ");
      } else {
        snprintf(r0, 17, "GPU %3d%%", sys.gpuPct);
        writeRow(0, r0);
        drawBar(8, 0, sys.gpuPct, 8);

        if (sys.gpuTemp < 0)
          snprintf(r1, 17, "V:%2d.%d/%2d.%dGB",
                   sys.gpuVramUsed/10, sys.gpuVramUsed%10,
                   sys.gpuVramTotal/10, sys.gpuVramTotal%10);
        else
          snprintf(r1, 17, "V:%d.%d/%d.%dG %2dC",
                   sys.gpuVramUsed/10, sys.gpuVramUsed%10,
                   sys.gpuVramTotal/10, sys.gpuVramTotal%10,
                   sys.gpuTemp);
        writeRow(1, r1);
      }
      break;
    }
    case 4: { // DISK
      char rs[8], ws[8];
      fmtSpeed(rs, sys.diskReadKB);
      fmtSpeed(ws, sys.diskWriteKB);
      snprintf(r0, 17, "R:%-6s W:%-6s", rs, ws);
      writeRow(0, r0);

      snprintf(r1, 17, "DSK %3d%% ", sys.diskPct);
      writeRow(1, r1);
      drawBar(9, 1, sys.diskPct, 7);
      break;
    }
    case 5: { // NETWORK
      char in[8], out[8];
      fmtSpeed(in, sys.netInKB);
      fmtSpeed(out, sys.netOutKB);
      snprintf(r0, 17, "IN : %-6s/s   ", in);
      snprintf(r1, 17, "OUT: %-6s/s   ", out);
      rows(r0, r1);
      break;
    }
    case 6: { // BATTERY (condizionale)
      snprintf(r0, 17, "BAT %3d%%", sys.battPct);
      writeRow(0, r0);
      drawBar(8, 0, sys.battPct, 8);

      char tm[8];
      fmtMins(tm, sys.battRemMin);
      const char* ac = sys.battCharging ? "AC:Y" : "AC:N";
      snprintf(r1, 17, "%-8s   %s", tm, ac);
      writeRow(1, r1);
      break;
    }
  }
}

// =====================================================================
// LED bar segue la metrica dello schermo corrente
void updateLEDs() {
  if (!isLive()) {
    digitalWrite(LED_V, LOW);  digitalWrite(LED_G1, LOW);
    digitalWrite(LED_G2, LOW); digitalWrite(LED_R1, LOW);
    digitalWrite(LED_R2, LOW);
    return;
  }
  int16_t p;
  switch (scr) {
    case 0: { // overview: max(CPU,RAM,GPU)
      p = sys.cpuPct;
      if (sys.ramPct > p) p = sys.ramPct;
      if (sys.gpuPct > p) p = sys.gpuPct;
      break;
    }
    case 1: p = sys.cpuPct; break;
    case 2: p = sys.ramPct; break;
    case 3: p = sys.gpuPct < 0 ? 0 : sys.gpuPct; break;
    case 4: p = sys.diskPct; break;
    case 5: { // net: 0-10MB/s mappato 0-100
      int32_t mx = sys.netInKB > sys.netOutKB ? sys.netInKB : sys.netOutKB;
      p = (int16_t)((mx * 100) / 10240);
      if (p > 100) p = 100;
      break;
    }
    case 6: p = sys.battPct < 0 ? 0 : sys.battPct; break;
    default: p = 0;
  }
  digitalWrite(LED_V,  p > 20);
  digitalWrite(LED_G1, p > 40);
  digitalWrite(LED_G2, p > 60);
  digitalWrite(LED_R1, p > 80);
  digitalWrite(LED_R2, p > 95);
}

// =====================================================================
void handleNav() {
  unsigned long now = millis();
  if (now - lastNav < NAV_COOL) return;
  int y = analogRead(JOY_Y);
  if (y < JOY_UP) {
    scr = (scr == 0) ? (numScreens - 1) : (scr - 1);
    scrChanged = true;
    lastNav = now;
  } else if (y > JOY_DN) {
    scr = (scr + 1) % numScreens;
    scrChanged = true;
    lastNav = now;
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
      rxLen = 0; // overflow → scarta
    }
  }
}

void parseFrame(char* line) {
  lastFrameMs = millis();
  heartbeatToggle = !heartbeatToggle;

  char* tok = line;
  while (*tok) {
    char* end = strchr(tok, ';');
    if (end) *end = '\0';
    char* colon = strchr(tok, ':');
    if (colon) {
      *colon = '\0';
      applyTag(tok, colon + 1);
    }
    if (!end) break;
    tok = end + 1;
  }
}

void applyTag(const char* tag, const char* val) {
  if      (!strcmp(tag, "CU")) sys.cpuPct       = (int16_t)atoi(val);
  else if (!strcmp(tag, "CT")) sys.cpuTemp      = (int16_t)atoi(val);
  else if (!strcmp(tag, "CF")) sys.cpuFreqMHz   = atol(val);
  else if (!strcmp(tag, "RU")) sys.ramPct       = (int16_t)atoi(val);
  else if (!strcmp(tag, "RT")) sys.ramUsedGB    = (int16_t)atoi(val);
  else if (!strcmp(tag, "RR")) sys.ramTotalGB   = (int16_t)atoi(val);
  else if (!strcmp(tag, "GU")) sys.gpuPct       = (int16_t)atoi(val);
  else if (!strcmp(tag, "GT")) sys.gpuTemp      = (int16_t)atoi(val);
  else if (!strcmp(tag, "GV")) sys.gpuVramUsed  = (int16_t)atoi(val);
  else if (!strcmp(tag, "GA")) sys.gpuVramTotal = (int16_t)atoi(val);
  else if (!strcmp(tag, "DR")) sys.diskReadKB   = atol(val);
  else if (!strcmp(tag, "DW")) sys.diskWriteKB  = atol(val);
  else if (!strcmp(tag, "DD")) sys.diskPct      = (int16_t)atoi(val);
  else if (!strcmp(tag, "NI")) sys.netInKB      = atol(val);
  else if (!strcmp(tag, "NO")) sys.netOutKB     = atol(val);
  else if (!strcmp(tag, "BP")) {
    sys.battPct = (int16_t)atoi(val);
    if (sys.battPct >= 0 && numScreens < 7) numScreens = 7;
  }
  else if (!strcmp(tag, "BR")) sys.battRemMin   = (int16_t)atoi(val);
  else if (!strcmp(tag, "BC")) sys.battCharging = (int16_t)atoi(val);
}
