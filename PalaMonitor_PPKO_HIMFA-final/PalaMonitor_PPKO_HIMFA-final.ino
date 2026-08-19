/*
  ============================================================
  ALAT PEMANTAU SUHU & TIMER PEMASAKAN PALA
  PPKO HIMFA  -  versi hemat RAM (perbaikan OLED)
  ------------------------------------------------------------
  Kenapa versi ini hemat RAM:
    Buffer layar OLED 128x64 butuh 1024 byte RAM sekaligus,
    sementara Arduino UNO/Nano hanya punya 2048 byte.
    Kalau sisa RAM kurang, oled.begin() mengembalikan false dan
    layar tidak menyala sama sekali. Karena itu:
      - Semua kalimat disimpan di PROGMEM (flash), bukan RAM.
      - Tidak ada objek String sama sekali.
      - Teks baris atas dibaca langsung dari flash tanpa disalin.
      - Nama status dicetak lewat F(), tidak disimpan di RAM.
      - oled.begin() dipanggil paling awal, saat RAM paling lega.
  ------------------------------------------------------------
  Wiring:
    MAX6675 : SCK 13, CS 10, SO 12
    OLED    : SDA A4, SCL A5   (0x3C)
    LCD 16x2: SDA A4, SCL A5   (0x27)
    Buzzer  : pin 8
    Tombol START : pin 2 -> GND   (INPUT_PULLUP, tanpa resistor)
    Tombol RESET : pin 3 -> GND
  ============================================================
*/

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <max6675.h>
#include <avr/pgmspace.h>

// ================= DEBUG =================
#define DEBUG_MODE true
#define DEBUG_INTERVAL 1000UL

// ================= PIN CONFIG =================
#define BUZZER_PIN     8
#define BTN_START_PIN  2
#define BTN_RESET_PIN  3
#define MAX6675_SCK   13
#define MAX6675_CS    10
#define MAX6675_SO    12

// ================= LCD & OLED =================
#define LCD_ADDR      0x27
#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1

LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);
Adafruit_SSD1306 oled(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
MAX6675 thermocouple(MAX6675_SCK, MAX6675_CS, MAX6675_SO);

// ============================================================
//  DEFINISI TIPE DATA (wajib di atas fungsi pertama)
// ============================================================
enum StatusAlat { ST_IDLE, ST_TUNGGU_SUHU, ST_MASAK, ST_SELESAI };

struct Tombol {
  uint8_t pin;
  bool lastRaw;
  bool stabil;
  unsigned long lastChange;
};

// Scroll bisa membaca dari dua sumber:
//   srcP != NULL -> teks di PROGMEM (hemat RAM, untuk kalimat tetap)
//   srcP == NULL -> teks di buf     (untuk tulisan timer yang berubah)
#define MAKS_TEKS_RAM 24
struct Scroll {
  const char* srcP;
  char buf[MAKS_TEKS_RAM];
  uint8_t len;
  uint8_t pos;
  unsigned long last;
};

// ============================================================
//  ===============  PARAMETER YANG BISA DIUBAH  ==============
// ============================================================
float SUHU_TARGET     = 100.0;   // suhu kerja yang diinginkan (C)
float TOLERANSI_BAWAH = 5.0;     // dianggap TURUN kalau < TARGET - nilai ini
float TOLERANSI_ATAS  = 5.0;     // dianggap OVER  kalau > TARGET + nilai ini

unsigned long DURASI_TOTAL = 1UL * 60UL * 1000UL;   // 1 MENIT

// ---- Kata-kata. Lebih dari 16 karakter otomatis berjalan ----
const char TEKS_SAMBUTAN[] PROGMEM = "Halo Selamat pagi :) ini ttg dari PPKO HIMFA";
const char TEKS_TEKAN[]    PROGMEM = "Tekan button untuk mulai";
const char TEKS_TUNGGU[]   PROGMEM = "Suhu belum sesuai, menunggu panas";
const char TEKS_MASAK[]    PROGMEM = "Pala sedang dimasak";
const char TEKS_PAUSE[]    PROGMEM = "Suhu turun! timer dijeda";
const char TEKS_OVER[]     PROGMEM = "Suhu terlalu tinggi! turunkan api";
const char TEKS_SIAP[]     PROGMEM = "Pala sudah siap!";
const char TEKS_RESET[]    PROGMEM = "Tekan RESET";

// ---- Pengaturan lain ----
const unsigned long KECEPATAN_SCROLL = 350;
const unsigned long INTERVAL_SENSOR  = 500;
const unsigned long INTERVAL_LAYAR   = 200;
const uint8_t DETIK_BEEP_AKHIR       = 5;

// ---- Aturan alarm suhu (beep 3x panjang) ----
const unsigned long ALARM_BEEP_ON        = 250;   // lama tiap beep alarm
const unsigned long ALARM_BEEP_OFF       = 120;   // jeda antar beep alarm
const unsigned long INTERVAL_ULANG_ALARM = 5000;  // ulangi selama kondisi bertahan
// ============================================================

// ================= STATE =================
StatusAlat status = ST_IDLE;

// nama status dicetak lewat F() supaya tidak memakan RAM
void cetakStatusSerial(StatusAlat s) {
  switch (s) {
    case ST_IDLE:        Serial.print(F("IDLE"));        break;
    case ST_TUNGGU_SUHU: Serial.print(F("TUNGGU_SUHU")); break;
    case ST_MASAK:       Serial.print(F("MASAK"));       break;
    case ST_SELESAI:     Serial.print(F("SELESAI"));     break;
  }
}

void cetakStatusOled(StatusAlat s) {
  switch (s) {
    case ST_IDLE:        oled.print(F("IDLE"));  break;
    case ST_TUNGGU_SUHU: oled.print(F("PANAS")); break;
    case ST_MASAK:       oled.print(F("MASAK")); break;
    case ST_SELESAI:     oled.print(F("SIAP"));  break;
  }
}

// ================= VARIABEL RUNTIME =================
float suhuSaatIni    = 0;
bool  sensorError    = false;
bool  oledOk         = false;
unsigned long sisaMs = 0;
unsigned long lastTick = 0;

unsigned long lastSensorRead = 0;
unsigned long lastDisplay    = 0;
unsigned long lastDebug      = 0;
unsigned long lastAlarmOver  = 0;
unsigned long lastAlarmTurun = 0;
bool alarmOverAktif  = false;
bool alarmTurunAktif = false;
bool timerJeda = false;
int lastDetikBeep = -1;

// ================= BUZZER NON-BLOCKING =================
int  beepSisa  = 0;
bool beepNyala = false;
unsigned long beepOn = 100, beepOff = 100, beepLast = 0;

void mulaiBeep(int jumlah, unsigned long durasiOn, unsigned long durasiOff) {
  beepSisa  = jumlah;
  beepOn    = durasiOn;
  beepOff   = durasiOff;
  beepNyala = false;
  beepLast  = 0;
}

void updateBuzzer(unsigned long now) {
  if (beepSisa <= 0 && !beepNyala) {
    digitalWrite(BUZZER_PIN, LOW);
    return;
  }
  if (!beepNyala) {
    if (now - beepLast >= beepOff) {
      beepNyala = true;
      digitalWrite(BUZZER_PIN, HIGH);
      beepLast = now;
    }
  } else {
    if (now - beepLast >= beepOn) {
      beepNyala = false;
      digitalWrite(BUZZER_PIN, LOW);
      beepLast = now;
      beepSisa--;
    }
  }
}

// ================= TOMBOL =================
Tombol btnStart = {BTN_START_PIN, HIGH, HIGH, 0};
Tombol btnReset = {BTN_RESET_PIN, HIGH, HIGH, 0};

bool tombolDitekan(Tombol &t, unsigned long now) {
  bool raw = digitalRead(t.pin);
  if (raw != t.lastRaw) {
    t.lastRaw = raw;
    t.lastChange = now;
  }
  if (now - t.lastChange > 40) {
    if (raw != t.stabil) {
      t.stabil = raw;
      if (t.stabil == LOW) return true;
    }
  }
  return false;
}

// ================= TEKS BERJALAN =================
Scroll baris0;
Scroll baris1;
char lcdCache0[17];
char lcdCache1[17];

char scrollChar(Scroll &s, uint8_t i) {
  return s.srcP ? (char)pgm_read_byte(s.srcP + i) : s.buf[i];
}

// pasang teks dari PROGMEM (tidak disalin ke RAM sama sekali)
void setScrollP(Scroll &s, const char* teksP) {
  if (s.srcP == teksP) return;
  s.srcP = teksP;
  s.len  = strlen_P(teksP);
  s.pos  = 0;
  s.last = 0;
}

// pasang teks biasa dari RAM (untuk tulisan timer yang berubah tiap detik)
void setScrollRam(Scroll &s, const char* teks) {
  if (s.srcP == NULL && strcmp(s.buf, teks) == 0) return;
  s.srcP = NULL;
  strncpy(s.buf, teks, MAKS_TEKS_RAM - 1);
  s.buf[MAKS_TEKS_RAM - 1] = '\0';
  uint8_t l = strlen(s.buf);
  if (l <= 16) s.pos = 0;          // teks pendek tidak perlu digeser
  s.len = l;
}

void jendelaScroll(Scroll &s, unsigned long now, char* out) {
  if (s.len <= 16) {
    uint8_t i = 0;
    for (; i < s.len; i++) out[i] = scrollChar(s, i);
    for (; i < 16; i++)    out[i] = ' ';
  } else {
    uint8_t total = s.len + 3;                 // jeda 3 spasi lalu diulang
    if (now - s.last >= KECEPATAN_SCROLL) {
      s.last = now;
      s.pos++;
      if (s.pos >= total) s.pos = 0;
    }
    for (uint8_t i = 0; i < 16; i++) {
      uint8_t idx = s.pos + i;
      if (idx >= total) idx -= total;
      out[i] = (idx < s.len) ? scrollChar(s, idx) : ' ';
    }
  }
  out[16] = '\0';
}

void tulisLcd(uint8_t baris, const char* isi, char* cache) {
  if (strcmp(isi, cache) == 0) return;
  strcpy(cache, isi);
  lcd.setCursor(0, baris);
  lcd.print(isi);
}

// ================= UTILITAS =================
void formatWaktu(unsigned long detik, char* out) {
  unsigned long menit = detik / 60;
  unsigned long sd    = detik % 60;
  out[0] = '0' + (menit / 10) % 10;
  out[1] = '0' + menit % 10;
  out[2] = ':';
  out[3] = '0' + (sd / 10) % 10;
  out[4] = '0' + sd % 10;
  out[5] = '\0';
}

bool suhuCukup() { return !sensorError && suhuSaatIni >= (SUHU_TARGET - TOLERANSI_BAWAH); }
bool suhuOver()  { return !sensorError && suhuSaatIni >  (SUHU_TARGET + TOLERANSI_ATAS); }

// suhu dianggap STABIL hanya kalau berada di dalam jendela kerja:
//   (TARGET - TOLERANSI_BAWAH)  s/d  (TARGET + TOLERANSI_ATAS)
// Timer hanya berjalan saat kondisi ini terpenuhi.
bool suhuStabil() { return suhuCukup() && !suhuOver(); }

int sisaRam() {
  extern int __heap_start, *__brkval;
  int v;
  return (int)&v - (__brkval == 0 ? (int)&__heap_start : (int)__brkval);
}

// ============================================================
void setup() {
  Serial.begin(9600);

  Serial.println();
  Serial.println(F("============================================"));
  Serial.println(F(" PEMANTAU SUHU & TIMER PALA - PPKO HIMFA"));
  Serial.print  (F(" Sisa RAM sebelum OLED : "));
  Serial.print  (sisaRam());
  Serial.println(F("  (butuh >1024)"));

  // ---- OLED dinyalakan PALING AWAL, saat RAM masih paling lega ----
  oledOk = oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (!oledOk) oledOk = oled.begin(SSD1306_SWITCHCAPVCC, 0x3D);

  Serial.print  (F(" Sisa RAM sesudah OLED : "));
  Serial.println(sisaRam());
  Serial.print  (F(" Status OLED           : "));
  Serial.println(oledOk ? F("OK") : F("GAGAL - RAM kurang"));

  if (oledOk) {
    oled.setTextColor(SSD1306_WHITE);
    oled.setTextWrap(false);
    oled.clearDisplay();
    oled.fillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, SSD1306_WHITE);
    oled.display();
    delay(600);
    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.println(F("PPKO HIMFA"));
    oled.println(F("Memulai..."));
    oled.display();
  }

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  pinMode(BTN_START_PIN, INPUT_PULLUP);
  pinMode(BTN_RESET_PIN, INPUT_PULLUP);

  baris0.srcP = NULL; baris0.buf[0] = '\0'; baris0.len = 0; baris0.pos = 0; baris0.last = 0;
  baris1.srcP = NULL; baris1.buf[0] = '\0'; baris1.len = 0; baris1.pos = 0; baris1.last = 0;
  lcdCache0[0] = '\0';
  lcdCache1[0] = '\0';

  lcd.init();
  lcd.backlight();
  lcd.clear();

  Serial.println(F(" Tombol START pin 2 | RESET pin 3"));
  Serial.println(F(" Perintah serial: start / reset / suhu <nilai> / timer <detik>"));
  Serial.println(F("============================================"));

  delay(500);                 // MAX6675 butuh waktu stabil
  masukIdle();
}

// ============================================================
void loop() {
  unsigned long now = millis();

  bacaSuhu(now);
  cekTombol(now);
  cekSerial();
  updateStatus(now);
  updateBuzzer(now);
  updateDisplay(now);
  debugPeriodik(now);
}

// ================= SENSOR =================
void bacaSuhu(unsigned long now) {
  if (now - lastSensorRead < INTERVAL_SENSOR) return;
  lastSensorRead = now;

  float t = thermocouple.readCelsius();
  if (isnan(t)) {
    sensorError = true;
    if (DEBUG_MODE) Serial.println(F("[ERROR] Thermocouple gagal dibaca (NaN)"));
  } else {
    sensorError = false;
    suhuSaatIni = t;
  }
}

// ================= TOMBOL =================
void cekTombol(unsigned long now) {
  if (tombolDitekan(btnStart, now)) {
    if (DEBUG_MODE) Serial.println(F("[TOMBOL] START ditekan"));
    mulaiBeep(1, 80, 80);
    aksiStart(now);
  }
  if (tombolDitekan(btnReset, now)) {
    if (DEBUG_MODE) Serial.println(F("[TOMBOL] RESET ditekan"));
    mulaiBeep(1, 250, 80);
    masukIdle();
  }
}

void aksiStart(unsigned long now) {
  if (status == ST_IDLE || status == ST_SELESAI) {
    sisaMs   = DURASI_TOTAL;
    lastTick = now;
    lastDetikBeep = -1;
    timerJeda = false;
    if (suhuStabil()) {
      gantiStatus(ST_MASAK, now);
      mulaiBeep(2, 120, 120);
    } else {
      gantiStatus(ST_TUNGGU_SUHU, now);
    }
  } else {
    if (DEBUG_MODE) Serial.println(F("[INFO] Proses berjalan, tekan RESET dulu"));
  }
}

void masukIdle() {
  status = ST_IDLE;
  sisaMs = DURASI_TOTAL;
  lastDetikBeep = -1;
  timerJeda = false;
  lcd.clear();
  lcdCache0[0] = '\0';
  lcdCache1[0] = '\0';
  if (DEBUG_MODE) Serial.println(F("[STATE] -> IDLE (menunggu tombol START)"));
}

void gantiStatus(StatusAlat baru, unsigned long now) {
  if (status == baru) return;
  status = baru;
  lastTick = now;
  if (DEBUG_MODE) {
    Serial.print(F("[STATE] -> "));
    cetakStatusSerial(status);
    Serial.println();
  }
}

// ================= ALARM SUHU =================
// beep 3x panjang saat suhu OVER, dan saat suhu TURUN di tengah pemasakan
void cekAlarmSuhu(unsigned long now) {
  if (sensorError || status == ST_IDLE) {
    alarmOverAktif  = false;
    alarmTurunAktif = false;
    return;
  }

  // ---- SUHU OVER ----
  if (suhuOver()) {
    if (!alarmOverAktif || now - lastAlarmOver >= INTERVAL_ULANG_ALARM) {
      alarmOverAktif = true;
      lastAlarmOver  = now;
      mulaiBeep(3, ALARM_BEEP_ON, ALARM_BEEP_OFF);
      if (DEBUG_MODE) {
        Serial.print(F("[ALARM] SUHU OVER: "));
        Serial.print(suhuSaatIni, 1);
        Serial.print(F(" C (batas "));
        Serial.print(SUHU_TARGET + TOLERANSI_ATAS, 1);
        Serial.println(F(" C) - beep 3x"));
      }
    }
  } else {
    alarmOverAktif = false;
  }

  // ---- SUHU TURUN (hanya saat sedang memasak) ----
  if (status == ST_MASAK && !suhuCukup()) {
    if (!alarmTurunAktif || now - lastAlarmTurun >= INTERVAL_ULANG_ALARM) {
      alarmTurunAktif = true;
      lastAlarmTurun  = now;
      mulaiBeep(3, ALARM_BEEP_ON, ALARM_BEEP_OFF);
      if (DEBUG_MODE) {
        Serial.print(F("[ALARM] SUHU TURUN: "));
        Serial.print(suhuSaatIni, 1);
        Serial.print(F(" C (minimal "));
        Serial.print(SUHU_TARGET - TOLERANSI_BAWAH, 1);
        Serial.println(F(" C) - beep 3x, timer dijeda"));
      }
    }
  } else {
    alarmTurunAktif = false;
  }
}

// ================= LOGIKA UTAMA =================
void updateStatus(unsigned long now) {
  cekAlarmSuhu(now);

  switch (status) {
    case ST_TUNGGU_SUHU:
      if (suhuStabil()) {
        gantiStatus(ST_MASAK, now);
        mulaiBeep(2, 120, 120);
      }
      break;

    case ST_MASAK: {
      unsigned long delta = now - lastTick;
      lastTick = now;

      // ---- TIMER HANYA JALAN KALAU SUHU DI DALAM JENDELA KERJA ----
      // keluar jendela (terlalu rendah ATAU terlalu tinggi) -> hitung
      // mundur dibekukan, delta waktunya dibuang.
      if (!suhuStabil()) {
        if (!timerJeda) {
          timerJeda = true;
          if (DEBUG_MODE) {
            Serial.print(F("[TIMER] DIJEDA - suhu "));
            Serial.print(suhuSaatIni, 1);
            Serial.print(F("C di luar jendela "));
            Serial.print(SUHU_TARGET - TOLERANSI_BAWAH, 1);
            Serial.print(F("-"));
            Serial.print(SUHU_TARGET + TOLERANSI_ATAS, 1);
            Serial.println(F("C"));
          }
        }
        break;
      }

      if (timerJeda) {
        timerJeda = false;
        if (DEBUG_MODE) Serial.println(F("[TIMER] Suhu stabil lagi - hitung mundur dilanjutkan"));
      }

      if (sisaMs > delta) sisaMs -= delta;
      else                sisaMs = 0;

      int detikSisa = (sisaMs + 999) / 1000;

      if (detikSisa <= DETIK_BEEP_AKHIR && detikSisa > 0 && detikSisa != lastDetikBeep) {
        lastDetikBeep = detikSisa;
        mulaiBeep(1, 100, 60);
        if (DEBUG_MODE) {
          Serial.print(F("[BEEP] Hitung mundur: "));
          Serial.println(detikSisa);
        }
      }

      if (sisaMs == 0) {
        gantiStatus(ST_SELESAI, now);
        mulaiBeep(5, 300, 150);
        Serial.println(F("[INFO] TIMER SELESAI - PALA SUDAH SIAP"));
      }
      break;
    }

    default: break;
  }
}

// ================= DISPLAY =================
void updateDisplay(unsigned long now) {
  if (now - lastDisplay < INTERVAL_LAYAR) return;
  lastDisplay = now;

  unsigned long detikSisa = (sisaMs + 999) / 1000;
  char jam[6];
  formatWaktu(detikSisa, jam);

  // ---------- OLED: SUHU ----------
  if (oledOk) {
    oled.clearDisplay();
    oled.setTextColor(SSD1306_WHITE);
    oled.setTextWrap(false);
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.print(F("Suhu Pala"));

    oled.setCursor(80, 0);
    cetakStatusOled(status);
    oled.setCursor(122, 0);
    oled.print(((now / 500) % 2) ? '*' : ' ');

    oled.setTextSize(2);
    oled.setCursor(0, 16);
    if (sensorError) {
      oled.print(F("--.- C"));
    } else {
      oled.print(suhuSaatIni, 1);
      oled.print(F(" C"));
    }

    oled.setTextSize(1);
    oled.setCursor(0, 40);
    oled.print(F("Target "));
    oled.print(SUHU_TARGET, 0);
    oled.print(F("C  "));
    oled.print(jam);
    if (status == ST_MASAK && timerJeda) oled.print(F(" JEDA"));

    oled.setCursor(0, 54);
    if (sensorError)             oled.print(F("SENSOR ERROR"));
    else if (suhuOver())         oled.print(F("!! SUHU OVER !!"));
    else if (status == ST_IDLE)  oled.print(F("Siap dimulai"));
    else if (!suhuCukup())       oled.print(F("Suhu belum sesuai"));
    else if (status == ST_MASAK) oled.print(F("Sedang dimasak"));
    else                         oled.print(F("Pala sudah siap"));
    oled.display();
  }

  // ---------- LCD: STATUS + TIMER ----------
  char bawah[24];

  switch (status) {
    case ST_IDLE:
      setScrollP(baris0, TEKS_SAMBUTAN);
      setScrollP(baris1, TEKS_TEKAN);
      break;

    case ST_TUNGGU_SUHU:
      setScrollP(baris0, suhuOver() ? TEKS_OVER : TEKS_TUNGGU);
      snprintf(bawah, sizeof(bawah), "Sisa %s (jeda)", jam);
      setScrollRam(baris1, bawah);
      break;

    case ST_MASAK:
      if (suhuOver())        setScrollP(baris0, TEKS_OVER);
      else if (!suhuCukup()) setScrollP(baris0, TEKS_PAUSE);
      else                   setScrollP(baris0, TEKS_MASAK);
      if (suhuStabil()) snprintf(bawah, sizeof(bawah), "Sisa waktu %s", jam);
      else              snprintf(bawah, sizeof(bawah), "Sisa %s DIJEDA", jam);
      setScrollRam(baris1, bawah);
      break;

    case ST_SELESAI:
      setScrollP(baris0, TEKS_SIAP);
      setScrollP(baris1, TEKS_RESET);
      break;
  }

  char tampil[17];
  jendelaScroll(baris0, now, tampil);
  tulisLcd(0, tampil, lcdCache0);
  jendelaScroll(baris1, now, tampil);
  tulisLcd(1, tampil, lcdCache1);
}

// ================= DEBUG SERIAL =================
void debugPeriodik(unsigned long now) {
  if (!DEBUG_MODE) return;
  if (now - lastDebug < DEBUG_INTERVAL) return;
  lastDebug = now;

  char jam[6];
  formatWaktu((sisaMs + 999) / 1000, jam);

  Serial.print(F("[DEBUG] t="));
  Serial.print(now / 1000);
  Serial.print(F("s | status="));
  cetakStatusSerial(status);
  Serial.print(F(" | suhu="));
  if (sensorError) Serial.print(F("ERR"));
  else             Serial.print(suhuSaatIni, 1);
  Serial.print(F("C | target="));
  Serial.print(SUHU_TARGET, 1);
  Serial.print(F("C | sisa="));
  Serial.print(jam);
  Serial.print(F(" | btnStart="));
  Serial.print(digitalRead(BTN_START_PIN) == LOW ? F("TEKAN") : F("lepas"));
  Serial.print(F(" | btnReset="));
  Serial.print(digitalRead(BTN_RESET_PIN) == LOW ? F("TEKAN") : F("lepas"));
  Serial.print(F(" | oled="));
  Serial.print(oledOk ? F("ok") : F("mati"));
  Serial.print(F(" | ram="));
  Serial.println(sisaRam());
}

// ================= PERINTAH SERIAL =================
char cmdBuf[20];
uint8_t cmdLen = 0;

void cekSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (cmdLen > 0) {
        cmdBuf[cmdLen] = '\0';
        prosesPerintah(cmdBuf);
        cmdLen = 0;
      }
    } else if (cmdLen < sizeof(cmdBuf) - 1) {
      cmdBuf[cmdLen++] = c;
    }
  }
}

void prosesPerintah(char* cmd) {
  if (strcmp(cmd, "start") == 0) {
    Serial.println(F("[SERIAL] Perintah START"));
    mulaiBeep(1, 80, 80);
    aksiStart(millis());
  } else if (strcmp(cmd, "reset") == 0) {
    Serial.println(F("[SERIAL] Perintah RESET"));
    masukIdle();
  } else if (strncmp(cmd, "suhu ", 5) == 0) {
    SUHU_TARGET = atof(cmd + 5);
    Serial.print(F("[SERIAL] Suhu target = "));
    Serial.println(SUHU_TARGET, 1);
  } else if (strncmp(cmd, "timer ", 6) == 0) {
    DURASI_TOTAL = (unsigned long)atol(cmd + 6) * 1000UL;
    if (status == ST_IDLE) sisaMs = DURASI_TOTAL;
    Serial.print(F("[SERIAL] Durasi = "));
    Serial.print(DURASI_TOTAL / 1000);
    Serial.println(F(" detik"));
  } else {
    Serial.println(F("[SERIAL] Perintah tidak dikenal"));
  }
}
