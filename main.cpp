// ============================================================
//  TOOTH CHECKER v3 — KODE FINAL (v3)
//  Sensor  : TCRT5000 x2 + HC-SR04
//  Output  : LCD 16x2
//  Mode    : Scan otomatis real-time
//
//  SCORING ADAPTIF:
//    HCSR bisa baca → TCRT 60% + HCSR 40%
//    HCSR error     → TCRT 100% (otomatis)
//
//  THRESHOLD HASIL KALIBRASI:
//    TCRT_LAYAK     = 150   (Rata < 150  → skor TCRT 100%)
//    TCRT_PERHATIAN = 800   (Rata < 800  → interpolasi)
//                           (Rata >= 800 → skor TCRT 0%)
//    HCSR_BARU      = 4.3cm (baseline sikat baru)
//    HCSR_AUS       = 4.8cm (batas tidak layak)
//
//  STATUS AKHIR:
//    Skor >= 65 → LAYAK
//    Skor >= 45 → PERLU PERHATIAN
//    Skor <  45 → GANTI SIKAT!
//
//  WIRING:
//    TCRT kiri  A0 → resistor 10kΩ → GPIO 34
//    TCRT kanan A0 → resistor 10kΩ → GPIO 32
//    TCRT VCC       → 3.3V
//    TCRT GND       → GND
//    HC-SR04 VCC    → 5V
//    HC-SR04 GND    → GND
//    HC-SR04 TRIG   → GPIO 5
//    HC-SR04 ECHO   → voltage divider → GPIO 18
//    LCD VCC        → 5V
//    LCD GND        → GND
//    LCD SDA        → GPIO 21
//    LCD SCL        → GPIO 22
// ============================================================

#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ── PIN ──────────────────────────────────────────────────────
#define PIN_TCRT_KIRI   34
#define PIN_TCRT_KANAN  32
#define PIN_TRIG         5
#define PIN_ECHO        18

// ── LCD ──────────────────────────────────────────────────────
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ── THRESHOLD KALIBRASI ──────────────────────────────────────
#define TCRT_LAYAK       150
#define TCRT_PERHATIAN   800
#define HCSR_BARU        4.3f
#define HCSR_AUS         4.8f
#define SKOR_LAYAK        65
#define SKOR_PERHATIAN    45

// ── FILTER MOVING AVERAGE (3 sampel = respons cepat) ────────
#define SAMPEL 3
int   buf_kiri[SAMPEL]  = {0};
int   buf_kanan[SAMPEL] = {0};
float buf_hcsr[SAMPEL]  = {0};
int   idx_buf = 0;

// ── BACA ADC 5x RATA-RATA ────────────────────────────────────
int bacaADC(int pin) {
  long total = 0;
  for (int i = 0; i < 5; i++) {
    total += analogRead(pin);
    delay(2);
  }
  return (int)(total / 5);
}

// ── FILTER INTEGER ───────────────────────────────────────────
int filterInt(int* buf, int nilai) {
  buf[idx_buf] = nilai;
  long sum = 0;
  for (int i = 0; i < SAMPEL; i++) sum += buf[i];
  return (int)(sum / SAMPEL);
}

// ── BACA JARAK HC-SR04 ───────────────────────────────────────
float bacaJarak() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);

  long durasi = pulseIn(PIN_ECHO, HIGH, 25000);
  if (durasi == 0) return -1;
  float cm = durasi / 58.0f;
  if (cm < 1.5f || cm > 12.0f) return -1;
  return cm;
}

// ── FILTER FLOAT ─────────────────────────────────────────────
float filterFloat(float* buf, float nilai) {
  if (nilai < 0) {
    // Kalau error, jangan masukkan ke buffer
    // Hitung rata dari yang valid saja
    float sum = 0; int cnt = 0;
    for (int i = 0; i < SAMPEL; i++) {
      if (buf[i] > 0) { sum += buf[i]; cnt++; }
    }
    if (cnt == 0) return -1;
    return sum / cnt;
  }
  buf[idx_buf] = nilai;
  float sum = 0; int cnt = 0;
  for (int i = 0; i < SAMPEL; i++) {
    if (buf[i] > 0) { sum += buf[i]; cnt++; }
  }
  if (cnt == 0) return -1;
  return sum / cnt;
}

// ── SKOR TCRT (0-100) ────────────────────────────────────────
int skorTCRT(int rata) {
  if (rata <= TCRT_LAYAK)     return 100;
  if (rata >= TCRT_PERHATIAN) return 0;
  return map(rata, TCRT_LAYAK, TCRT_PERHATIAN, 100, 0);
}

// ── SKOR HCSR (0-100) ────────────────────────────────────────
int skorHCSR(float cm) {
  if (cm < 0)          return -1;  // error = tidak dipakai
  if (cm <= HCSR_BARU) return 100;
  if (cm >= HCSR_AUS)  return 0;
  float rasio = (cm - HCSR_BARU) / (HCSR_AUS - HCSR_BARU);
  return (int)(100.0f - (rasio * 100.0f));
}

// ── SKOR GABUNGAN ADAPTIF ────────────────────────────────────
// Kalau HCSR error → TCRT 100%
// Kalau HCSR oke   → TCRT 60% + HCSR 40%
int hitungSkor(int s_tcrt, int s_hcsr) {
  if (s_hcsr < 0) {
    // HCSR error — pakai TCRT 100%
    return s_tcrt;
  }
  return (int)((s_tcrt * 0.60f) + (s_hcsr * 0.40f));
}

// ── TAMPIL LCD (tanpa lcd.clear agar tidak flicker) ──────────
void tampilLCD(String b1, String b2) {
  lcd.setCursor(0, 0);
  String s1 = b1 + "                ";
  lcd.print(s1.substring(0, 16));
  lcd.setCursor(0, 1);
  String s2 = b2 + "                ";
  lcd.print(s2.substring(0, 16));
}

// ── SETUP ────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);

  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  digitalWrite(PIN_TRIG, LOW);

  analogReadResolution(12);
  Wire.begin(21, 22);

  lcd.init();
  lcd.backlight();

  lcd.setCursor(0, 0); lcd.print("TOOTH CHECKER v3");
  lcd.setCursor(0, 1); lcd.print("Initializing...");
  delay(2000);
  lcd.clear();

  // Isi buffer awal
  for (int i = 0; i < SAMPEL; i++) {
    buf_kiri[i]  = bacaADC(PIN_TCRT_KIRI);
    buf_kanan[i] = bacaADC(PIN_TCRT_KANAN);
    float raw = bacaJarak();
    buf_hcsr[i] = (raw > 0) ? raw : 0;
    delay(30);
  }

  tampilLCD("Masukkan sikat..", "Scan otomatis..");
  Serial.println("Tooth Checker v3 siap — scan otomatis aktif");
  Serial.println("L=TCRT kiri | R=TCRT kanan | Rata | HCSR | Skor | Status");
  Serial.println("-----------------------------------------------------------");
}

// ── LOOP ─────────────────────────────────────────────────────
void loop() {
  // Baca TCRT
  int raw_kiri  = bacaADC(PIN_TCRT_KIRI);
  int raw_kanan = bacaADC(PIN_TCRT_KANAN);
  int f_kiri    = filterInt(buf_kiri,  raw_kiri);
  int f_kanan   = filterInt(buf_kanan, raw_kanan);

  // Baca HCSR
  float raw_hcsr = bacaJarak();
  float f_hcsr   = filterFloat(buf_hcsr, raw_hcsr);

  idx_buf = (idx_buf + 1) % SAMPEL;

  int rata   = (f_kiri + f_kanan) / 2;
  int s_tcrt = skorTCRT(rata);
  int s_hcsr = skorHCSR(f_hcsr);
  int skor   = hitungSkor(s_tcrt, s_hcsr);

  // Tentukan mode scoring untuk info
  String mode = (s_hcsr < 0) ? "TCRT100%" : "TCRT60+HC40%";

  // Tampil LCD
  if (skor >= SKOR_LAYAK) {
    tampilLCD("STATUS: LAYAK",
              "Skor:" + String(skor) + "%");
  } else if (skor >= SKOR_PERHATIAN) {
    tampilLCD("PERLU PERHATIAN",
              "Skor:" + String(skor) + "%");
  } else {
    tampilLCD("GANTI SIKAT!",
              "Skor:" + String(skor) + "%");
  }

  // Serial Monitor
  Serial.print("L:"); Serial.print(f_kiri);
  Serial.print(" R:"); Serial.print(f_kanan);
  Serial.print(" Rata:"); Serial.print(rata);
  Serial.print(" | HCSR:");
  if (f_hcsr < 0) Serial.print("ERR");
  else { Serial.print(f_hcsr, 1); Serial.print("cm"); }
  Serial.print(" | Skor:"); Serial.print(skor);
  Serial.print("% ["); Serial.print(mode); Serial.print("] | ");
  if      (skor >= SKOR_LAYAK)     Serial.println("LAYAK");
  else if (skor >= SKOR_PERHATIAN) Serial.println("PERHATIAN");
  else                              Serial.println("TIDAK LAYAK");

  delay(300);
}