/*
  ================================================================
  TES OLED SAJA
  ----------------------------------------------------------------
  Upload sketch ini SENDIRIAN. LCD dan MAX6675 boleh tetap terpasang
  kabelnya, tapi tidak dipakai di sini. Tujuannya menghilangkan semua
  kemungkinan gangguan lain, supaya jelas OLED-nya bermasalah atau tidak.

  Buka Serial Monitor, baud 9600.
  ================================================================
*/

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 64      // kalau panelmu tipis memanjang (0.91"), ganti jadi 32
#define OLED_RESET    -1

Adafruit_SSD1306 oled(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

bool oledOk = false;
uint8_t alamatPakai = 0;

int sisaRam() {
  extern int __heap_start, *__brkval;
  int v;
  return (int)&v - (__brkval == 0 ? (int)&__heap_start : (int)__brkval);
}

bool adaDiAlamat(uint8_t alamat) {
  Wire.beginTransmission(alamat);
  return (Wire.endTransmission() == 0);
}

void setup() {
  Serial.begin(9600);
  while (!Serial) { }
  Wire.begin();

  Serial.println();
  Serial.println(F("======== TES OLED SAJA ========"));

  Serial.print(F("1. Sisa RAM sebelum begin() : "));
  Serial.println(sisaRam());
  Serial.println(F("   (butuh minimal 1024 byte untuk buffer 128x64)"));

  Serial.print(F("2. Ping 0x3C : "));
  Serial.println(adaDiAlamat(0x3C) ? F("MENJAWAB") : F("diam"));
  Serial.print(F("   Ping 0x3D : "));
  Serial.println(adaDiAlamat(0x3D) ? F("MENJAWAB") : F("diam"));

  Serial.println(F("3. Mencoba oled.begin(0x3C)..."));
  oledOk = oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (oledOk) {
    alamatPakai = 0x3C;
  } else {
    Serial.println(F("   gagal. Mencoba 0x3D..."));
    oledOk = oled.begin(SSD1306_SWITCHCAPVCC, 0x3D);
    if (oledOk) alamatPakai = 0x3D;
  }

  Serial.print(F("4. Hasil begin() : "));
  Serial.println(oledOk ? F("BERHASIL") : F("GAGAL"));
  Serial.print(F("   Sisa RAM sesudah : "));
  Serial.println(sisaRam());

  if (!oledOk) {
    Serial.println(F("\n>> begin() GAGAL."));
    Serial.println(F("   Kalau sisa RAM di langkah 1 masih di atas 1200,"));
    Serial.println(F("   berarti BUKAN masalah RAM -> cek wiring/modul."));
    return;
  }

  Serial.print(F("   Alamat yang dipakai : 0x"));
  Serial.println(alamatPakai, HEX);

  // ---- UJI 1: seluruh piksel menyala ----
  Serial.println(F("\n>> UJI 1 (3 detik): layar harus PUTIH PENUH"));
  oled.clearDisplay();
  oled.fillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, SSD1306_WHITE);
  oled.display();
  delay(3000);

  // ---- UJI 2: kotak garis tepi ----
  Serial.println(F(">> UJI 2 (3 detik): garis kotak mengelilingi tepi layar"));
  oled.clearDisplay();
  oled.drawRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, SSD1306_WHITE);
  oled.drawLine(0, 0, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1, SSD1306_WHITE);
  oled.display();
  delay(3000);

  // ---- UJI 3: tulisan ----
  Serial.println(F(">> UJI 3: tulisan + angka berjalan"));
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(0, 0);
  oled.println(F("PPKO HIMFA"));
  oled.println(F("Tes tulisan OK"));
  oled.display();
  delay(2000);
}

unsigned long hitung = 0;

void loop() {
  if (!oledOk) {
    delay(2000);
    return;
  }

  hitung++;

  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(0, 0);
  oled.print(F("Counter (harus naik)"));

  oled.setTextSize(2);
  oled.setCursor(0, 20);
  oled.print(hitung);

  oled.setTextSize(1);
  oled.setCursor(0, 50);
  oled.print(F("RAM: "));
  oled.print(sisaRam());
  oled.display();

  Serial.print(F("[LOOP] counter="));
  Serial.print(hitung);
  Serial.print(F("  ram="));
  Serial.println(sisaRam());

  delay(500);
}
