/*
 * Ferrari Corse 296 GT3 - Multi-Screen Dashboard
 * Elegoo R3 UNO
 *
 * ── PIN MAP ───────────────────────────────────────────────
 * LCD      : RS=7, E=8, D4=9, D5=10, D6=11, D7=12
 * JOY X    : A0  → Throttle axis (asse originale)
 * JOY Y    : A1  → Navigazione schermate (su/giù)  ← NUOVO
 * JOY SW   : A2  → Pulsante (INPUT_PULLUP)          ← NUOVO
 * LED verde : 2
 * LED gial1 : 3
 * LED gial2 : 4
 * LED ross1 : 5
 * LED ross2 : 6
 *
 * ── SCHERMATE ─────────────────────────────────────────────
 * [1/4] THR  - Throttle % + barra LED + avviso SHIFT
 * [2/4] RPM  - RPM simulato (mappa dal throttle)
 * [3/4] TEMP - Temperatura motore simulata
 * [4/4] LAP  - Lap timer (avvia/ferma con pulsante SW)
 *
 * ── NAVIGAZIONE ───────────────────────────────────────────
 * Joystick Y in su   → schermata precedente
 * Joystick Y in giù  → schermata successiva
 * Pulsante SW        → azione contestuale (solo su LAP: start/stop/reset)
 */

#include <LiquidCrystal.h>

// ── LCD ───────────────────────────────────────────────────
LiquidCrystal lcd(7, 8, 9, 10, 11, 12);

// ── JOYSTICK ──────────────────────────────────────────────
const int JOY_X  = A0;
const int JOY_Y  = A1;
const int JOY_SW = A2;   // LOW quando premuto (INPUT_PULLUP)

// ── LED THROTTLE BAR ──────────────────────────────────────
const int LED_VERDE   = 2;
const int LED_GIAL1   = 3;
const int LED_GIAL2   = 4;
const int LED_ROSS1   = 5;
const int LED_ROSS2   = 6;

// ── SOGLIE ────────────────────────────────────────────────
const int  DEADZONE_X     = 550;   // sotto questa soglia = throttle 0
const int  JOY_UP_THRESH  = 380;   // Y < 380 → su
const int  JOY_DN_THRESH  = 640;   // Y > 640 → giù
const long NAV_COOLDOWN   = 400;   // ms tra cambi schermata
const long BTN_COOLDOWN   = 250;   // ms debounce pulsante
const long LCD_REFRESH    = 80;    // ms tra refresh LCD

// ── SCHERMATE ─────────────────────────────────────────────
const int NUM_SCREENS = 4;
int currentScreen     = 0;
bool screenChanged    = true;   // forza clear all'avvio

// ── DATI SENSORI ──────────────────────────────────────────
int   throttle   = 0;
int   rpm        = 0;
float engTemp    = 60.0;  // Celsius, parte a freddo

// ── LAP TIMER ─────────────────────────────────────────────
enum LapState { LAP_IDLE, LAP_RUNNING, LAP_STOPPED };
LapState lapState      = LAP_IDLE;
unsigned long lapStart = 0;
unsigned long lapTime  = 0;   // ms dell'ultimo giro

// ── TIMING ────────────────────────────────────────────────
unsigned long lastNav    = 0;
unsigned long lastBtn    = 0;
unsigned long lastLCD    = 0;

// ── PROTOTIPI ─────────────────────────────────────────────
void updateSensors();
void handleNav();
void handleButton();
void updateLEDs();
void refreshLCD();
void drawScreen0();
void drawScreen1();
void drawScreen2();
void drawScreen3();
String lcdLine(String s);         // pad a 16 char
String formatLapTime(unsigned long ms);

// ═════════════════════════════════════════════════════════
void setup() {
  pinMode(LED_VERDE,  OUTPUT);
  pinMode(LED_GIAL1,  OUTPUT);
  pinMode(LED_GIAL2,  OUTPUT);
  pinMode(LED_ROSS1,  OUTPUT);
  pinMode(LED_ROSS2,  OUTPUT);
  pinMode(JOY_SW, INPUT_PULLUP);

  lcd.begin(16, 2);

  // Splash di avvio
  lcd.setCursor(0, 0); lcd.print(" Ferrari Corse  ");
  lcd.setCursor(0, 1); lcd.print("  296 GT3  v2.0 ");
  delay(2000);
  lcd.clear();
}

// ═════════════════════════════════════════════════════════
void loop() {
  updateSensors();
  handleNav();
  handleButton();
  updateLEDs();

  if (screenChanged || millis() - lastLCD >= LCD_REFRESH) {
    if (screenChanged) {
      lcd.clear();          // clear solo al cambio schermata → no flickering
      screenChanged = false;
    }
    refreshLCD();
    lastLCD = millis();
  }
}

// ── SENSORI ───────────────────────────────────────────────
void updateSensors() {
  int rawX = analogRead(JOY_X);
  throttle  = (rawX > DEADZONE_X) ? map(rawX, DEADZONE_X, 1023, 0, 100) : 0;

  // RPM simulato: idle 800 → max 8500
  rpm = map(throttle, 0, 100, 800, 8500);

  // Temperatura motore simulata
  if (throttle > 60)        engTemp += 0.04;
  else if (throttle < 20 && engTemp > 60.0) engTemp -= 0.02;
  engTemp = constrain(engTemp, 60.0, 125.0);

  // Aggiorna lap timer se in corsa
  if (lapState == LAP_RUNNING) {
    lapTime = millis() - lapStart;
  }
}

// ── NAVIGAZIONE ───────────────────────────────────────────
void handleNav() {
  unsigned long now = millis();
  if (now - lastNav < NAV_COOLDOWN) return;

  int rawY = analogRead(JOY_Y);

  if (rawY < JOY_UP_THRESH) {
    currentScreen = (currentScreen - 1 + NUM_SCREENS) % NUM_SCREENS;
    screenChanged = true;
    lastNav = now;
  } else if (rawY > JOY_DN_THRESH) {
    currentScreen = (currentScreen + 1) % NUM_SCREENS;
    screenChanged = true;
    lastNav = now;
  }
}

// ── PULSANTE SW ───────────────────────────────────────────
void handleButton() {
  unsigned long now = millis();
  if (now - lastBtn < BTN_COOLDOWN) return;
  if (digitalRead(JOY_SW) != LOW) return;

  lastBtn = now;

  // Il pulsante agisce solo sulla schermata LAP [3/4]
  if (currentScreen == 3) {
    if (lapState == LAP_IDLE || lapState == LAP_STOPPED) {
      lapStart = millis();
      lapTime  = 0;
      lapState = LAP_RUNNING;
    } else {  // LAP_RUNNING → STOP
      lapTime  = millis() - lapStart;
      lapState = LAP_STOPPED;
    }
  }
}

// ── LED THROTTLE BAR ──────────────────────────────────────
void updateLEDs() {
  digitalWrite(LED_VERDE,  (throttle > 20));
  digitalWrite(LED_GIAL1,  (throttle > 40));
  digitalWrite(LED_GIAL2,  (throttle > 60));
  digitalWrite(LED_ROSS1,  (throttle > 80));
  digitalWrite(LED_ROSS2,  (throttle > 95));  // limitatore
}

// ── REFRESH LCD ───────────────────────────────────────────
void refreshLCD() {
  switch (currentScreen) {
    case 0: drawScreen0(); break;
    case 1: drawScreen1(); break;
    case 2: drawScreen2(); break;
    case 3: drawScreen3(); break;
  }
}

// ── [1/4] THROTTLE ────────────────────────────────────────
void drawScreen0() {
  String row0 = "[1/4] THR: ";
  row0 += throttle;
  row0 += "%";

  String row1;
  if (throttle > 95)     row1 = "!!! SHIFT UP !!!";
  else if (throttle > 80) row1 = "PUSH  PUSH  PUSH";
  else                    row1 = "MONZA - SECTOR 1";

  lcd.setCursor(0, 0); lcd.print(lcdLine(row0));
  lcd.setCursor(0, 1); lcd.print(lcdLine(row1));
}

// ── [2/4] RPM ─────────────────────────────────────────────
void drawScreen1() {
  String row0 = "[2/4] RPM";
  String row1 = String(rpm) + " rpm";

  // Barra grafica RPM (8 blocchi max)
  // ogni blocco = ~1000 rpm
  int bars = map(rpm, 800, 8500, 0, 7);
  String bar = " [";
  for (int i = 0; i < 7; i++) bar += (i < bars) ? "#" : "-";
  bar += "]";
  row1 += bar;

  lcd.setCursor(0, 0); lcd.print(lcdLine(row0));
  lcd.setCursor(0, 1); lcd.print(lcdLine(row1));
}

// ── [3/4] TEMPERATURA MOTORE ──────────────────────────────
void drawScreen2() {
  String row0 = "[3/4] TEMP MOTOR";

  String row1 = String((int)engTemp) + " C  ";
  if (engTemp > 105)      row1 += "!! HOT !!";
  else if (engTemp > 90)  row1 += "WARM";
  else                    row1 += "OK";

  lcd.setCursor(0, 0); lcd.print(lcdLine(row0));
  lcd.setCursor(0, 1); lcd.print(lcdLine(row1));
}

// ── [4/4] LAP TIMER ───────────────────────────────────────
void drawScreen3() {
  String row0 = "[4/4] LAP TIMER";

  String row1;
  if (lapState == LAP_IDLE) {
    row1 = "SW=Start        ";
  } else if (lapState == LAP_RUNNING) {
    row1 = ">> " + formatLapTime(lapTime);
  } else {  // STOPPED
    row1 = "OK " + formatLapTime(lapTime) + " SW=RST";
  }

  lcd.setCursor(0, 0); lcd.print(lcdLine(row0));
  lcd.setCursor(0, 1); lcd.print(lcdLine(row1));
}

// ── UTILITY ───────────────────────────────────────────────

// Porta la stringa esattamente a 16 char (tronca o riempie con spazi)
String lcdLine(String s) {
  while (s.length() < 16) s += ' ';
  return s.substring(0, 16);
}

// Formatta ms → M:SS.mm (es. 1:23.45)
String formatLapTime(unsigned long ms) {
  unsigned long centis = (ms / 10) % 100;
  unsigned long secs   = (ms / 1000) % 60;
  unsigned long mins   = ms / 60000;

  String t = String(mins) + ":";
  if (secs < 10) t += "0";
  t += String(secs) + ".";
  if (centis < 10) t += "0";
  t += String(centis);
  return t;
}
