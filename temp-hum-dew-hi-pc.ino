#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "Adafruit_SHT31.h"

// LCD (First I2C Bus: Wire)
#define LCD_SDA 26
#define LCD_SCL 27
LiquidCrystal_I2C lcd(0x27, 20, 4);

// SHT31 (Second I2C Bus)
#define SHT_SDA 21
#define SHT_SCL 22
Adafruit_SHT31 sht31;

// PC telemetry state
float cpuTemp = NAN;
float gpuTemp = NAN;
unsigned long lastPcDataMs = 0;
const unsigned long PC_TIMEOUT_MS = 5000;

String serialBuffer = "";

// Custom char slots 0-4
#define FACE_HAPPY    0
#define FACE_NEUTRAL  1
#define FACE_SAD      2
#define FACE_BAD      3
#define FACE_DEAD     4

// Face byte patterns
byte faceHappy[8]   = {B00000, B01010, B00000, B00000, B10001, B01110, B00000, B00000};
byte faceNeutral[8] = {B00000, B01010, B00000, B00000, B00000, B11111, B00000, B00000};
byte faceSad[8]     = {B00000, B01010, B00000, B00000, B01110, B10001, B00000, B00000};
byte faceBad[8]     = {B00000, B01010, B00000, B00000, B01110, B10001, B00000, B00000};
byte faceDead[8]    = {B00000, B10101, B00000, B00000, B00000, B11111, B00000, B00000};

// ---- Helpers ----

float computeDewPoint(float t, float rh) {
  const float a = 17.27;
  const float b = 237.7;
  float alpha = (a * t) / (b + t) + log(rh / 100.0);
  return (b * alpha) / (a - alpha);
}

float computeHeatIndex(float t, float rh) {
  float T = t * 9.0 / 5.0 + 32.0;
  float R = rh;
  float HI = 0.5 * (T + 61.0 + ((T - 68.0) * 1.2) + (R * 0.094));
  if (HI > 80.0) {
    HI = -42.379 + 2.04901523 * T + 10.14333127 * R
         - 0.22475541 * T * R - 0.00683783 * T * T
         - 0.05481717 * R * R + 0.00122874 * T * T * R
         + 0.00085282 * T * R * R - 0.00000199 * T * T * R * R;
  }
  return (HI - 32.0) * 5.0 / 9.0;
}

// Choose face index based on heat index
byte faceForHeatIndex(float hi) {
  if (hi < 27.0)  return FACE_HAPPY;
  if (hi < 32.0)  return FACE_NEUTRAL;
  if (hi < 40.0)  return FACE_SAD;
  if (hi < 54.0)  return FACE_BAD;
  return FACE_DEAD;
}

void printPadded(int col, int row, const String &s, int width) {
  lcd.setCursor(col, row);
  lcd.print(s);
  for (int i = s.length(); i < width; i++) lcd.print(' ');
}

void parsePcLine(const String &line) {
  int cpuIdx = line.indexOf("CPU:");
  int gpuIdx = line.indexOf("GPU:");
  if (cpuIdx < 0 || gpuIdx < 0) return;

  int cpuEnd = line.indexOf(';', cpuIdx);
  if (cpuEnd < 0) cpuEnd = line.length();

  String cpuStr = line.substring(cpuIdx + 4, cpuEnd);
  String gpuStr = line.substring(gpuIdx + 4);

  float c = cpuStr.toFloat();
  float g = gpuStr.toFloat();

  if (!isnan(c)) cpuTemp = c;
  if (!isnan(g)) gpuTemp = g;

  lastPcDataMs = millis();
}

void setup() {
  Serial.begin(115200);

  Wire.begin(LCD_SDA, LCD_SCL);
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.print("Initializing...");

  // Register custom faces
  lcd.createChar(FACE_HAPPY,   faceHappy);
  lcd.createChar(FACE_NEUTRAL, faceNeutral);
  lcd.createChar(FACE_SAD,     faceSad);
  lcd.createChar(FACE_BAD,     faceBad);
  lcd.createChar(FACE_DEAD,    faceDead);

  Wire1.begin(SHT_SDA, SHT_SCL);
  sht31 = Adafruit_SHT31(&Wire1);
  if (!sht31.begin(0x44)) {
    lcd.clear();
    lcd.print("SHT31 Error!");
    while (1);
  }

  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("Temp: ");
  lcd.setCursor(0, 1); lcd.print("Humidity: ");
}

void loop() {
  // ---- 1. Read serial from PC ----
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') {
      if (serialBuffer.length() > 0) {
        parsePcLine(serialBuffer);
        serialBuffer = "";
      }
    } else {
      serialBuffer += ch;
      if (serialBuffer.length() > 64) serialBuffer = "";
    }
  }

  // ---- 2. Read local sensor ----
  float temp = sht31.readTemperature();
  float hum  = sht31.readHumidity();

  // ---- 3. Top 2 rows (sensor) ----
  if (!isnan(temp)) printPadded(6, 0, String(temp, 1) + " C", 10);
  if (!isnan(hum))  printPadded(10, 1, String(hum, 1) + " %", 10);

  // ---- 4. Smiley at top-right of row 0 ----
  if (!isnan(temp) && !isnan(hum)) {
    float hi = computeHeatIndex(temp, hum);
    byte face = faceForHeatIndex(hi);
    lcd.setCursor(19, 0);
    lcd.write(face);
  }

  // ---- 5. Bottom 2 rows: PC or standalone ----
  bool pcConnected = (lastPcDataMs > 0) &&
                     (millis() - lastPcDataMs < PC_TIMEOUT_MS);

  if (pcConnected) {
    lcd.setCursor(0, 2); lcd.print("CPU: ");
    lcd.setCursor(0, 3); lcd.print("GPU: ");

    if (!isnan(cpuTemp)) printPadded(5, 2, String(cpuTemp, 1) + " C", 12);
    else                 printPadded(5, 2, "--.- C", 12);

    if (!isnan(gpuTemp)) printPadded(5, 3, String(gpuTemp, 1) + " C", 12);
    else                 printPadded(5, 3, "--.- C", 12);
  } else {
    if (!isnan(temp) && !isnan(hum)) {
      float dew = computeDewPoint(temp, hum);
      float hi  = computeHeatIndex(temp, hum);
      printPadded(0, 2, "Dew: " + String(dew, 1) + "C", 20);
      printPadded(0, 3, "HI:  " + String(hi, 1) + "C", 20);
    } else {
      printPadded(0, 2, "Sensor Error!", 20);
      printPadded(0, 3, "Check Connection!", 20);
    }
  }

  delay(500);
}.
