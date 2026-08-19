/*
  ================================================================
  TES TOMBOL SAJA
  ----------------------------------------------------------------
  Upload sendirian. Tidak memakai OLED/LCD/MAX6675 sama sekali,
  jadi loop() tidak pernah sibuk dan pasti menangkap setiap tekanan.

  Wiring yang benar:
    Tombol START : satu kaki ke pin 2, kaki seberangnya ke GND
    Tombol RESET : satu kaki ke pin 3, kaki seberangnya ke GND
    JANGAN ke 5V. Tidak perlu resistor.

  Buka Serial Monitor, baud 9600.
  ================================================================
*/

#define BTN_START_PIN 2
#define BTN_RESET_PIN 3

int lastStart = HIGH;
int lastReset = HIGH;
unsigned long lastLaporan = 0;
unsigned long jumlahStart = 0;
unsigned long jumlahReset = 0;

void setup() {
  Serial.begin(9600);
  while (!Serial) { }

  pinMode(BTN_START_PIN, INPUT_PULLUP);
  pinMode(BTN_RESET_PIN, INPUT_PULLUP);

  delay(50);

  Serial.println();
  Serial.println(F("======== TES TOMBOL ========"));
  Serial.print  (F("Kondisi awal pin 2 : "));
  Serial.println(digitalRead(BTN_START_PIN) == HIGH ? F("HIGH (benar)") : F("LOW  <- MASALAH"));
  Serial.print  (F("Kondisi awal pin 3 : "));
  Serial.println(digitalRead(BTN_RESET_PIN) == HIGH ? F("HIGH (benar)") : F("LOW  <- MASALAH"));
  Serial.println();
  Serial.println(F("Kalau ada yang LOW padahal tombol TIDAK ditekan,"));
  Serial.println(F("berarti kaki tombol salah pasang (kaki yang kamu pakai"));
  Serial.println(F("sudah tersambung permanen). Putar tombol 90 derajat."));
  Serial.println();
  Serial.println(F("Sekarang tekan tombolnya bergantian..."));
  Serial.println(F("----------------------------------------"));
}

void loop() {
  int s = digitalRead(BTN_START_PIN);
  int r = digitalRead(BTN_RESET_PIN);

  if (s != lastStart) {
    lastStart = s;
    if (s == LOW) {
      jumlahStart++;
      Serial.print(F(">> START DITEKAN   (total "));
      Serial.print(jumlahStart);
      Serial.println(F("x)"));
    } else {
      Serial.println(F("   START dilepas"));
    }
  }

  if (r != lastReset) {
    lastReset = r;
    if (r == LOW) {
      jumlahReset++;
      Serial.print(F(">> RESET DITEKAN   (total "));
      Serial.print(jumlahReset);
      Serial.println(F("x)"));
    } else {
      Serial.println(F("   RESET dilepas"));
    }
  }

  // laporan kondisi tiap 2 detik
  if (millis() - lastLaporan >= 2000) {
    lastLaporan = millis();
    Serial.print(F("[pantau] pin2="));
    Serial.print(s == LOW ? F("LOW(tertekan)") : F("HIGH(lepas)"));
    Serial.print(F("  pin3="));
    Serial.println(r == LOW ? F("LOW(tertekan)") : F("HIGH(lepas)"));
  }

  delay(5);
}
