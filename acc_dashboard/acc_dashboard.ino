/*
 * ACC Dashboard - Elegoo UNO R3
 * Ispirato a SimDisplay (fenegroni) — ogni carattere LCD è dato utile,
 * nessuna riga sprecata per navigazione.
 *
 * 10 schermate selezionabili con joystick Y.
 * Fallback demo mode quando nessun frame seriale arriva da >1s.
 *
 * ── PIN MAP ─────────────────────────────────────────────
 * LCD     RS=7 E=8 D4=9 D5=10 D6=11 D7=12
 * JOY X   A0   (throttle demo)
 * JOY Y   A1   (naviga schermate)
 * JOY SW  A2   (INPUT_PULLUP, azione contestuale)
 * LED bar 2(V) 3(G1) 4(G2) 5(R1) 6(R2)
 *
 * ── LAYOUT SCHERMATE (16x2, puro dato) ──────────────────
 *  0 INPUT   "THR:100  BRK:100"  "CLU:100  S:142  "
 *  1 DRIVE   "R:7892 G:3 S:148"  "########--------"
 *  2 LAP     "CUR  1:23.456   "  "BST  1:22.987   "
 *  3 DELTA   "dT:-0.432  P:03 "  "<<<|            "
 *  4 TYR T   "FL: 88  FR: 91  "  "RL: 86  RR: 85  "
 *  5 TYR P   "FL:27.4 FR:27.6 "  "RL:27.2 RR:27.3 "
 *  6 BRK T   "FL:420  FR:415  "  "RL:380  RR:378  "
 *  7 FUEL    "FUEL:42.5L  3lp "  "STINT   20:34   "
 *  8 SETUP   "ABS:3 TC:2 MAP:4"  "BrakeBias  54.1%"
 *  9 WEATHER "AIR:22 TRK:34C  "  "GRIP:98%  YELLOW"
 *
 * ── PROTOCOLLO SERIALE ──────────────────────────────────
 * Frame ASCII terminato \n, campi separati da ;
 * Esempio: T75;B30;C0;R7892;G3;S148;LT83547;LL84102;BL82301;
 *          DT-432;P3;FL42.5;FU3;TT88,91,86,85;TP27.4,27.6,27.2,27.3;
 *          BT420,415,380,378;ABS3;TC2;MP4;BB54.1;FG0;AT22;RT34;GR98;ST1234
 */

#include <LiquidCrystal.h>

// ── Hardware ──────────────────────────────────────────────
LiquidCrystal lcd(7, 8, 9, 10, 11, 12);

const uint8_t JOY_X  = A0;
const uint8_t JOY_Y  = A1;
const uint8_t JOY_SW = A2;

const uint8_t LED_V  = 2;
const uint8_t LED_G1 = 3;
const uint8_t LED_G2 = 4;
const uint8_t LED_R1 = 5;
const uint8_t LED_R2 = 6;

// ── Soglie ────────────────────────────────────────────────
const int  DEADZONE_X    = 550;
const int  JOY_UP        = 380;
const int  JOY_DN        = 640;
const unsigned long NAV_COOL  = 400;
const unsigned long BTN_COOL  = 250;
const unsigned long LCD_RATE  = 100;   // ms tra aggiornamenti LCD
const unsigned long LIVE_TO   = 1000;  // ms senza frame → demo
const unsigned long BLINK_INT = 80;    // ms per semi-periodo blink cambio marcia
const uint8_t  NUM_SCR    = 10;
const uint16_t BUF_SIZE   = 256;

// ── Telemetria ────────────────────────────────────────────
struct Tel {
  // inputs
  uint8_t  thr, brk, clu;
  // drive
  uint16_t rpm;
  uint16_t maxRpm;
  int8_t   gear;          // -1=R 0=N 1..8
  uint16_t speed;
  // lap
  int32_t  curLap, lastLap, bestLap;
  // delta / race
  int32_t  delta;
  uint8_t  pos;
  // tyre temps °C
  int16_t  tt[4];         // FL FR RL RR
  // tyre pressure psi
  float    tp[4];
  // brake temps °C
  int16_t  bt[4];
  // fuel
  float    fuelL;
  uint8_t  fuelLaps;
  // setup
  uint8_t  absV, tcV, mapV;
  float    bb;            // brake bias %
  // weather
  int8_t   airT, roadT;
  uint8_t  grip;
  uint8_t  flag;          // 0=none 1=blue 2=yel 3=wht 4=chk 5=pen 6=grn
  // stint
  uint16_t stintLeft;     // s
};

Tel tel;
Tel old;                  // double-buffer: solo i campi cambiati vanno in LCD
unsigned long lastFrameMs = 0;

// ── Demo ──────────────────────────────────────────────────
float demoTemp = 60.0;

// ── Stato ─────────────────────────────────────────────────
uint8_t       scr         = 0;
bool          scrChanged  = true;
unsigned long lastNav     = 0;
unsigned long lastBtn     = 0;
unsigned long lastLCD     = 0;
bool          blinkState  = false;     // stato lampeggio LED
unsigned long lastBlink   = 0;

char rxBuf[BUF_SIZE];
uint8_t rxLen = 0;

// ─────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  pinMode(LED_V,  OUTPUT); pinMode(LED_G1, OUTPUT);
  pinMode(LED_G2, OUTPUT); pinMode(LED_R1, OUTPUT);
  pinMode(LED_R2, OUTPUT); pinMode(JOY_SW, INPUT_PULLUP);

  memset(&tel, 0, sizeof(tel));
  tel.maxRpm = 7000;               // default
  memset(&old, 0xFF, sizeof(old)); // forza aggiornamento iniziale

  lcd.begin(16, 2);
  lcd.setCursor(0, 0); lcd.print("  ACC Dashboard ");
  lcd.setCursor(0, 1); lcd.print(" 10 schermate   ");
  delay(1500);
  lcd.clear();
}

void loop() {
  parseSerial();
  handleNav();
  handleButton();
  if (!isLive()) updateDemo();
  updateLEDs();

  unsigned long now = millis();
  if (scrChanged || now - lastLCD >= LCD_RATE) {
    if (scrChanged) { lcd.clear(); scrChanged = false; }
    drawScreen(scr);
    memcpy(&old, &tel, sizeof(tel));
    lastLCD = now;
  }
}

// ── Helpers ───────────────────────────────────────────────
bool isLive() { return millis() - lastFrameMs < LIVE_TO; }

// Stampa stringa a col,row SOLO se diversa dal frame precedente
// (risparmia cicli LCD e riduce sfarfallio dei digit invariati)
static char _row[2][17];

void lcdPrint(uint8_t col, uint8_t row, const char* s) {
  lcd.setCursor(col, row);
  lcd.print(s);
}

// Costruisce una riga di esattamente 16 char (pad con spazi)
void pad16(char* out, const char* s) {
  uint8_t i = 0;
  while (i < 16 && s[i]) { out[i] = s[i]; i++; }
  while (i < 16) out[i++] = ' ';
  out[16] = '\0';
}

// Scrivi riga 0 e riga 1 intere (solo se cambiate)
void rows(const char* r0, const char* r1) {
  char b0[17], b1[17];
  pad16(b0, r0); pad16(b1, r1);
  if (memcmp(b0, _row[0], 16)) {
    lcd.setCursor(0, 0); lcd.print(b0);
    memcpy(_row[0], b0, 16);
  }
  if (memcmp(b1, _row[1], 16)) {
    lcd.setCursor(0, 1); lcd.print(b1);
    memcpy(_row[1], b1, 16);
  }
}

// Flag → stringa breve
const char* flagStr(uint8_t f) {
  switch (f) {
    case 1: return "BLUE  "; case 2: return "YELLOW";
    case 3: return "WHITE "; case 4: return "CHKRD ";
    case 5: return "PENALY"; case 6: return "GREEN ";
    default: return "      ";
  }
}

// Formatta millisecondi → "M:SS.CC" (7 char)
void fmtMs(char* out, int32_t ms) {
  if (ms <= 0) { strcpy(out, "--:--.--"); return; }
  uint32_t m  = ms / 60000;
  uint32_t s  = (ms / 1000) % 60;
  uint32_t cc = (ms / 10) % 100;
  sprintf(out, "%lu:%02lu.%02lu", m, s, cc);
}

// Formatta delta ms → "+X.XXX" o "-X.XXX"
void fmtDelta(char* out, int32_t ms) {
  char sign = ms >= 0 ? '+' : '-';
  if (ms < 0) ms = -ms;
  sprintf(out, "%c%d.%03d", sign, (int)(ms / 1000), (int)(ms % 1000));
}

// Gear -1=R 0=N 1..8
void fmtGear(char* out, int8_t g) {
  if (g == -1) strcpy(out, "R");
  else if (g == 0) strcpy(out, "N");
  else sprintf(out, "%d", g);
}

// ── 10 schermate ─────────────────────────────────────────
void drawScreen(uint8_t n) {
  char r0[17], r1[17], tmp[17], lap[9], bst[9], g[3];

  switch (n) {

    // 0 ─ INPUT: throttle / brake / clutch / speed
    case 0:
      sprintf(r0, "THR:%3d  BRK:%3d", tel.thr, tel.brk);
      sprintf(r1, "CLU:%3d  S:%3d  ", tel.clu, tel.speed);
      break;

    // 1 ─ DRIVE: RPM + barra / gear / speed
    case 1:
      fmtGear(g, tel.gear);
      sprintf(r0, "R:%4d G:%s S:%3d", tel.rpm, g, tel.speed);
      {
        uint16_t limit = (tel.maxRpm > 0) ? tel.maxRpm : 7000;
        uint8_t bars = (uint8_t)constrain((long)tel.rpm * 16 / limit, 0, 16);
        for (uint8_t i = 0; i < 16; i++) r1[i] = (i < bars) ? '#' : '-';
        r1[16] = '\0';
      }
      break;

    // 2 ─ LAP: giro corrente / best
    case 2:
      fmtMs(lap, tel.curLap);
      fmtMs(bst, tel.bestLap);
      sprintf(r0, "CUR  %s", lap);
      sprintf(r1, "BST  %s", bst);
      break;

    // 3 ─ DELTA + posizione + barra centrata
    case 3:
      fmtDelta(tmp, tel.delta);
      sprintf(r0, "dT:%-7s  P:%02d", tmp, tel.pos);
      {
        // barra 16 char, centro a col 7-8, |=divisore, < o > = delta
        int blocks = (int)constrain((long)tel.delta * 7 / 1000, -7, 7);
        for (int i = 0; i < 16; i++) {
          int rel = i - 7;
          if (i == 7)                           r1[i] = '|';
          else if (blocks < 0 && rel >= blocks && rel < 0) r1[i] = '<';
          else if (blocks > 0 && rel > 0 && rel <= blocks) r1[i] = '>';
          else                                  r1[i] = ' ';
        }
        r1[16] = '\0';
      }
      break;

    // 4 ─ TYRE TEMP
    case 4:
      sprintf(r0, "FL:%3d  FR:%3d  ", tel.tt[0], tel.tt[1]);
      sprintf(r1, "RL:%3d  RR:%3d  ", tel.tt[2], tel.tt[3]);
      break;

    // 5 ─ TYRE PRESSURE (psi, 1 decimale)
    case 5:
      sprintf(r0, "FL:%4.1f FR:%4.1f", tel.tp[0], tel.tp[1]);
      sprintf(r1, "RL:%4.1f RR:%4.1f", tel.tp[2], tel.tp[3]);
      break;

    // 6 ─ BRAKE TEMP
    case 6:
      sprintf(r0, "FL:%3d  FR:%3d  ", tel.bt[0], tel.bt[1]);
      sprintf(r1, "RL:%3d  RR:%3d  ", tel.bt[2], tel.bt[3]);
      break;

    // 7 ─ FUEL + stint
    case 7: {
      char fl[7]; dtostrf(tel.fuelL, 4, 1, fl);
      sprintf(r0, "FUEL:%sL %3dlp", fl, tel.fuelLaps);
      uint16_t mm = tel.stintLeft / 60, ss = tel.stintLeft % 60;
      sprintf(r1, "STINT   %02d:%02d   ", mm, ss);
    } break;

    // 8 ─ SETUP: ABS TC MAP + brake bias
    case 8: {
      sprintf(r0, "ABS:%d TC:%d MAP:%d", tel.absV, tel.tcV, tel.mapV);
      char bb[6]; dtostrf(tel.bb, 4, 1, bb);
      sprintf(r1, "BrakeBias  %s%%", bb);
    } break;

    // 9 ─ WEATHER + flag
    case 9:
      sprintf(r0, "AIR:%2d TRK:%2dC  ", tel.airT, tel.roadT);
      sprintf(r1, "GRIP:%2d%%  %s", tel.grip, flagStr(tel.flag));
      break;
  }

  rows(r0, r1);
}

// ── LED bar ───────────────────────────────────────────────
// Soglie:  V=75%  G1=80%  G2=85%  R1=90%  R2=95%
// Sopra 95%: TUTTI i LED lampeggiano → segnale cambio marcia!
void updateLEDs() {
  uint8_t pct;
  if (isLive()) {
    uint16_t limit = (tel.maxRpm > 0) ? tel.maxRpm : 7000;
    pct = (uint8_t)constrain((long)tel.rpm * 100 / limit, 0, 100);
  } else {
    pct = tel.thr;
  }

  if (pct > 95) {
    // SHIFT POINT: lampeggio rapido di tutti i LED
    unsigned long now = millis();
    if (now - lastBlink >= BLINK_INT) {
      blinkState = !blinkState;
      lastBlink  = now;
    }
    digitalWrite(LED_V,  blinkState);
    digitalWrite(LED_G1, blinkState);
    digitalWrite(LED_G2, blinkState);
    digitalWrite(LED_R1, blinkState);
    digitalWrite(LED_R2, blinkState);
  } else {
    // Scala progressiva normale
    blinkState = false;   // reset per prossima volta
    digitalWrite(LED_V,  pct > 75);
    digitalWrite(LED_G1, pct > 80);
    digitalWrite(LED_G2, pct > 85);
    digitalWrite(LED_R1, pct > 90);
    digitalWrite(LED_R2, false);   // R2 solo in blink mode
  }
}

// ── Demo mode ─────────────────────────────────────────────
void updateDemo() {
  int rawX = analogRead(JOY_X);
  tel.thr   = (rawX > DEADZONE_X) ? (uint8_t)map(rawX, DEADZONE_X, 1023, 0, 100) : 0;
  tel.brk   = 0; tel.clu = 0;
  tel.rpm   = map(tel.thr, 0, 100, 800, 8500);
  tel.gear  = (tel.thr < 10) ? 0 : min(6, (int)(tel.thr / 16) + 1);
  tel.speed = (uint16_t)map(tel.thr, 0, 100, 0, 280);

  if (tel.thr > 60)        demoTemp += 0.05;
  else if (tel.thr < 20 && demoTemp > 60.0) demoTemp -= 0.02;
  demoTemp = constrain(demoTemp, 60.0, 125.0);

  int16_t dt = (int16_t)demoTemp;
  for (int i = 0; i < 4; i++) { tel.tt[i] = dt; tel.tp[i] = 27.0; tel.bt[i] = 200; }
  tel.airT = 22; tel.roadT = 34; tel.grip = 98; tel.flag = 0;
  tel.fuelL = 42.5; tel.fuelLaps = 3;
  tel.absV = 3; tel.tcV = 2; tel.mapV = 4; tel.bb = 54.1;
}

// ── Navigazione ───────────────────────────────────────────
void handleNav() {
  unsigned long now = millis();
  if (now - lastNav < NAV_COOL) return;
  int y = analogRead(JOY_Y);
  if (y < JOY_UP) {
    scr = (scr + NUM_SCR - 1) % NUM_SCR;
    scrChanged = true; lastNav = now;
    memset(_row, 0, sizeof(_row));  // forza ridisegno completo
  } else if (y > JOY_DN) {
    scr = (scr + 1) % NUM_SCR;
    scrChanged = true; lastNav = now;
    memset(_row, 0, sizeof(_row));
  }
}

// ── Pulsante ──────────────────────────────────────────────
void handleButton() {
  unsigned long now = millis();
  if (now - lastBtn < BTN_COOL) return;
  if (digitalRead(JOY_SW) != LOW) return;
  lastBtn = now;
  if (scr == 2) { tel.lastLap = 0; tel.bestLap = 0; } // reset times display
}

// ── Serial parser ─────────────────────────────────────────
void parseSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (rxLen > 0) { rxBuf[rxLen] = '\0'; parseFrame(rxBuf); rxLen = 0; }
    } else if (rxLen < BUF_SIZE - 1) {
      rxBuf[rxLen++] = c;
    } else { rxLen = 0; }
  }
}

void parseFrame(char* line) {
  char* tok = line;
  while (*tok) {
    char* end = strchr(tok, ';');
    if (end) *end = '\0';
    if (*tok) {
      char* p = tok;
      while (*p && !(*p=='-'||*p=='.'||(*p>='0'&&*p<='9'))) p++;
      if (*p) {
        char tag[6]; uint8_t tl = p - tok;
        if (tl > 5) tl = 5;
        memcpy(tag, tok, tl); tag[tl] = '\0';
        applyTok(tag, p);
      }
    }
    if (!end) break;
    tok = end + 1;
  }
  lastFrameMs = millis();
}

void p4f(const char* v, float out[4]) {
  char b[32]; strncpy(b, v, 31); b[31]='\0';
  uint8_t i=0; char* p=b;
  while (i<4&&*p){out[i++]=atof(p); char* c=strchr(p,','); if(!c)break; p=c+1;}
}

void p4i(const char* v, int16_t out[4]) {
  char b[32]; strncpy(b, v, 31); b[31]='\0';
  uint8_t i=0; char* p=b;
  while (i<4&&*p){out[i++]=(int16_t)atoi(p); char* c=strchr(p,','); if(!c)break; p=c+1;}
}

void applyTok(const char* tag, const char* v) {
  if      (!strcmp(tag,"T"))   tel.thr      = (uint8_t)atoi(v);
  else if (!strcmp(tag,"B"))   tel.brk      = (uint8_t)atoi(v);
  else if (!strcmp(tag,"C"))   tel.clu      = (uint8_t)atoi(v);
  else if (!strcmp(tag,"R"))   tel.rpm      = (uint16_t)atoi(v);
  else if (!strcmp(tag,"MR"))  tel.maxRpm   = (uint16_t)atoi(v);
  else if (!strcmp(tag,"G"))   tel.gear     = (int8_t)atoi(v);
  else if (!strcmp(tag,"S"))   tel.speed    = (uint16_t)atoi(v);
  else if (!strcmp(tag,"LT"))  tel.curLap   = atol(v);
  else if (!strcmp(tag,"LL"))  tel.lastLap  = atol(v);
  else if (!strcmp(tag,"BL"))  tel.bestLap  = atol(v);
  else if (!strcmp(tag,"DT"))  tel.delta    = atol(v);
  else if (!strcmp(tag,"P"))   tel.pos      = (uint8_t)atoi(v);
  else if (!strcmp(tag,"FL"))  tel.fuelL    = atof(v);
  else if (!strcmp(tag,"FU"))  tel.fuelLaps = (uint8_t)atoi(v);
  else if (!strcmp(tag,"TT"))  p4i(v, tel.tt);
  else if (!strcmp(tag,"TP"))  p4f(v, tel.tp);
  else if (!strcmp(tag,"BT"))  p4i(v, tel.bt);
  else if (!strcmp(tag,"ABS")) tel.absV     = (uint8_t)atoi(v);
  else if (!strcmp(tag,"TC"))  tel.tcV      = (uint8_t)atoi(v);
  else if (!strcmp(tag,"MP"))  tel.mapV     = (uint8_t)atoi(v);
  else if (!strcmp(tag,"BB"))  tel.bb       = atof(v);
  else if (!strcmp(tag,"FG"))  tel.flag     = (uint8_t)atoi(v);
  else if (!strcmp(tag,"AT"))  tel.airT     = (int8_t)atoi(v);
  else if (!strcmp(tag,"RT"))  tel.roadT    = (int8_t)atoi(v);
  else if (!strcmp(tag,"GR"))  tel.grip     = (uint8_t)atoi(v);
  else if (!strcmp(tag,"ST"))  tel.stintLeft= (uint16_t)atoi(v);
}
