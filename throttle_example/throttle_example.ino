#include <LiquidCrystal.h>

// Inizializzazione LCD: Pin (RS=7, E=8, D4=9, D5=10, D6=11, D7=12)
// Questa configurazione non va in conflitto con i tuoi nuovi LED (2-6)
LiquidCrystal lcd(7, 8, 9, 10, 11, 12);

const int joyPin = A0; 
const int sogliaRiposo = 550; 

// Definizione dei 5 LED come richiesto
const int ledVerde   = 2; // 1 Verde
const int ledGiallo1 = 3; // 2 Gialli (3 e 4)
const int ledGiallo2 = 4;
const int ledRosso1  = 5; // 2 Rossi (5 e 6)
const int ledRosso2  = 6;

void setup() {
  // Configurazione di tutti i 5 pin LED come OUTPUT
  pinMode(ledVerde, OUTPUT);
  pinMode(ledGiallo1, OUTPUT);
  pinMode(ledGiallo2, OUTPUT);
  pinMode(ledRosso1, OUTPUT);
  pinMode(ledRosso2, OUTPUT);
  
  lcd.begin(16, 2);
  
  // Boot Sequence "Ferrari Corse"
  lcd.setCursor(0, 0);
  lcd.print("Ferrari Corse   ");
  lcd.setCursor(0, 1);
  lcd.print("296GT3          ");
  delay(2000);
  lcd.clear();
}

void loop() {
  int letturaGrezza = analogRead(joyPin);
  int throttle = 0;

  // Calcolo Throttle con Deadzone
  if (letturaGrezza > sogliaRiposo) {
    throttle = map(letturaGrezza, sogliaRiposo, 1023, 0, 100);
  } else {
    throttle = 0;
  }

  // 1. Controllo dei 5 LED (Logica Sequenziale GT3)
  digitalWrite(ledVerde,   (throttle > 20)); // Si accende al 20%
  digitalWrite(ledGiallo1, (throttle > 40)); // Si accende al 40%
  digitalWrite(ledGiallo2, (throttle > 60)); // Si accende al 60%
  digitalWrite(ledRosso1,  (throttle > 80)); // Si accende al 80%
  digitalWrite(ledRosso2,  (throttle > 95)); // Si accende al 95% (Limitatore)

  // 2. Aggiornamento LCD
  lcd.setCursor(0, 0);
  lcd.print("THR: ");
  lcd.print(throttle);
  lcd.print("%   "); 

  lcd.setCursor(0, 1);
  if (throttle > 95) {
    lcd.print("!!! SHIFT UP !!!");
  } else {
    lcd.print("MONZA - SECTOR 1");
  }

  delay(30); // Leggermente più veloce per una risposta racing reattiva
}