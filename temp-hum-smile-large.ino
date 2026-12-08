#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "Adafruit_SHT31.h"
#include <math.h>

// LCD (First I2C Bus: Wire)
#define LCD_SDA 26
#define LCD_SCL 27
LiquidCrystal_I2C lcd(0x27, 20, 4);

// SHT31 (Second I2C Bus)
#define SHT_SDA 21
#define SHT_SCL 22
Adafruit_SHT31 sht31;

// Min / max tracking since boot
float minTemp = 999, maxTemp = -999;
float minHum  = 999, maxHum  = -999;

// Smart LCD update tracking
float lastDrawnTemp = -999.0f;
float lastDrawnHum  = -999.0f;
unsigned long lastUpdateMs = 0;
const unsigned long UPDATE_INTERVAL_MS = 10000; // 10 seconds fallback refresh
const float TEMP_CHANGE_THRESHOLD = 0.2f;     // Minimum °C delta to redraw early
const float HUM_CHANGE_THRESHOLD  = 0.5f;     // Minimum %RH delta to redraw early

// Mood states tailored for Kerala's tropical climate
enum MoodState {
  MOOD_UNKNOWN = -1,
  MOOD_HAPPY   = 0,
  MOOD_NEUTRAL = 1,
  MOOD_SAD     = 2
};
MoodState currentMood = MOOD_UNKNOWN;

// ---- Custom characters (slots 0..7) ----
// 0..2: Building blocks for 4-row-tall big digits + small decimal dot (full block uses ROM 255 / 0xFF)
// 3: Round eyes (row 2, cols 17..18)
// 4..7: Dynamic mouth glyphs (4-col wide for happy & sad on row 3, cols 16..19; 2-col for neutral on cols 17..18)

byte charTopBar[8] = {
  0b11111,
  0b11111,
  0b11111,
  0b11111,
  0b00000,
  0b00000,
  0b00000,
  0b00000
};

byte charBottomBar[8] = {
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b11111,
  0b11111,
  0b11111,
  0b11111
};

// Compact dot near the baseline of row 3
byte charSmallDot[8] = {
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b01100,
  0b01100,
  0b00000
};

// Two round eyes
byte charSmileEyes[8] = {
  0b00000,
  0b01110,
  0b11111,
  0b11111,
  0b11111,
  0b01110,
  0b00000,
  0b00000
};

// 1) Wide Happy Smile across cols 16..19 (row 3)
byte charHappy1[8] = {
  0b00000,
  0b01110,
  0b00111,
  0b00011,
  0b00001,
  0b00000,
  0b00000,
  0b00000
};

byte charHappy2[8] = {
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b11111,
  0b11111,
  0b00000,
  0b00000
};

byte charHappy3[8] = {
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b11111,
  0b11111,
  0b00000,
  0b00000
};

byte charHappy4[8] = {
  0b00000,
  0b01110,
  0b11100,
  0b11000,
  0b10000,
  0b00000,
  0b00000,
  0b00000
};

// 2) Neutral flat mouth (2 columns wide: cols 17..18)
byte charNeutralL[8] = {
  0b00000,
  0b00000,
  0b00000,
  0b01111,
  0b01111,
  0b00000,
  0b00000,
  0b00000
};

byte charNeutralR[8] = {
  0b00000,
  0b00000,
  0b00000,
  0b11110,
  0b11110,
  0b00000,
  0b00000,
  0b00000
};

// 3) Wide Sad Frown across cols 16..19 (row 3)
byte charSad1[8] = {
  0b00000,
  0b00000,
  0b00001,
  0b00011,
  0b00111,
  0b01110,
  0b00000,
  0b00000
};

byte charSad2[8] = {
  0b00000,
  0b11111,
  0b11111,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00000
};

byte charSad3[8] = {
  0b00000,
  0b11111,
  0b11111,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00000
};

byte charSad4[8] = {
  0b00000,
  0b00000,
  0b10000,
  0b11000,
  0b11100,
  0b01110,
  0b00000,
  0b00000
};

#define IDX_TOP        0
#define IDX_BOT        1
#define IDX_DOT        2
#define IDX_SMILE_EYES 3
#define IDX_MOUTH_1    4
#define IDX_MOUTH_2    5
#define IDX_MOUTH_3    6
#define IDX_MOUTH_4    7

#define FULL_C  255  // Built-in HD44780 full block (0xFF)
#define SPACE_C 254  // Blank cell marker

// Each digit 0..9 is 3 columns wide by 4 rows tall: [row 0..3][col 0..2]
// Top bar = row 0 (IDX_TOP)
// Middle crossbar = bottom of row 1 (IDX_BOT)
// Lower vertical stem = row 2 (FULL_C)
// Bottom bar = row 3 (IDX_BOT)
const uint8_t BIG_DIGITS[10][4][3] = {
  // 0
  {
    { FULL_C,  IDX_TOP, FULL_C  },
    { FULL_C,  SPACE_C, FULL_C  },
    { FULL_C,  SPACE_C, FULL_C  },
    { FULL_C,  IDX_BOT, FULL_C  }
  },
  // 1
  {
    { IDX_TOP, FULL_C,  SPACE_C },
    { SPACE_C, FULL_C,  SPACE_C },
    { SPACE_C, FULL_C,  SPACE_C },
    { IDX_BOT, FULL_C,  IDX_BOT }
  },
  // 2
  {
    { IDX_TOP, IDX_TOP, FULL_C  },
    { IDX_BOT, IDX_BOT, FULL_C  },
    { FULL_C,  SPACE_C, SPACE_C },
    { FULL_C,  IDX_BOT, IDX_BOT }
  },
  // 3
  {
    { IDX_TOP, IDX_TOP, FULL_C },
    { SPACE_C, IDX_BOT, FULL_C },
    { SPACE_C, SPACE_C, FULL_C },
    { IDX_BOT, IDX_BOT, FULL_C }
  },
  // 4
  {
    { FULL_C,  SPACE_C, FULL_C  },
    { FULL_C,  IDX_BOT, FULL_C  },
    { SPACE_C, SPACE_C, FULL_C  },
    { SPACE_C, SPACE_C, FULL_C  }
  },
  // 5
  {
    { FULL_C,  IDX_TOP, IDX_TOP },
    { FULL_C,  IDX_BOT, IDX_BOT },
    { SPACE_C, SPACE_C, FULL_C  },
    { IDX_BOT, IDX_BOT, FULL_C  }
  },
  // 6
  {
    { FULL_C,  IDX_TOP, IDX_TOP },
    { FULL_C,  IDX_BOT, IDX_BOT },
    { FULL_C,  SPACE_C, FULL_C  },
    { FULL_C,  IDX_BOT, FULL_C  }
  },
  // 7
  {
    { IDX_TOP, IDX_TOP, FULL_C },
    { SPACE_C, SPACE_C, FULL_C },
    { SPACE_C, SPACE_C, FULL_C },
    { SPACE_C, SPACE_C, FULL_C }
  },
  // 8
  {
    { FULL_C, IDX_TOP, FULL_C },
    { FULL_C, IDX_BOT, FULL_C },
    { FULL_C, SPACE_C, FULL_C },
    { FULL_C, IDX_BOT, FULL_C }
  },
  // 9
  {
    { FULL_C,  IDX_TOP, FULL_C },
    { FULL_C,  IDX_BOT, FULL_C },
    { SPACE_C, SPACE_C, FULL_C },
    { IDX_BOT, IDX_BOT, FULL_C }
  }
};

// ---- Helper calculations ----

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

// Evaluates comfort for Kerala's tropical humid climate
MoodState evaluateKeralaComfort(float temp, float hum, float hi) {
  if (temp > 32.0 || hum > 82.0 || hi > 35.0 || temp < 20.0 || hum < 40.0) {
    return MOOD_SAD;
  }
  if (temp >= 22.0 && temp <= 29.0 && hum >= 45.0 && hum <= 70.0) {
    return MOOD_HAPPY;
  }
  return MOOD_NEUTRAL;
}

// ---- Display helpers ----

void initCustomChars() {
  lcd.createChar(IDX_TOP,        charTopBar);
  lcd.createChar(IDX_BOT,        charBottomBar);
  lcd.createChar(IDX_DOT,        charSmallDot);
  lcd.createChar(IDX_SMILE_EYES, charSmileEyes);
  lcd.createChar(IDX_MOUTH_1,    charHappy1);
  lcd.createChar(IDX_MOUTH_2,    charHappy2);
  lcd.createChar(IDX_MOUTH_3,    charHappy3);
  lcd.createChar(IDX_MOUTH_4,    charHappy4);
}

// Eyes on row 2 (cols 17..18); happy/sad mouth spans cols 16..19 on row 3
void drawLargeSmiley(int startCol, int startRow, MoodState mood) {
  if (mood != currentMood) {
    if (mood == MOOD_HAPPY) {
      lcd.createChar(IDX_MOUTH_1, charHappy1);
      lcd.createChar(IDX_MOUTH_2, charHappy2);
      lcd.createChar(IDX_MOUTH_3, charHappy3);
      lcd.createChar(IDX_MOUTH_4, charHappy4);
    } else if (mood == MOOD_NEUTRAL) {
      lcd.createChar(IDX_MOUTH_1, charNeutralL);
      lcd.createChar(IDX_MOUTH_2, charNeutralR);
    } else {
      lcd.createChar(IDX_MOUTH_1, charSad1);
      lcd.createChar(IDX_MOUTH_2, charSad2);
      lcd.createChar(IDX_MOUTH_3, charSad3);
      lcd.createChar(IDX_MOUTH_4, charSad4);
    }
    currentMood = mood;
  }

  lcd.setCursor(startCol, startRow);
  lcd.write(IDX_SMILE_EYES);
  lcd.write(IDX_SMILE_EYES);

  lcd.setCursor(16, startRow + 1);
  if (mood == MOOD_NEUTRAL) {
    lcd.print(' ');
    lcd.write(IDX_MOUTH_1);
    lcd.write(IDX_MOUTH_2);
    lcd.print(' ');
  } else {
    lcd.write(IDX_MOUTH_1);
    lcd.write(IDX_MOUTH_2);
    lcd.write(IDX_MOUTH_3);
    lcd.write(IDX_MOUTH_4);
  }
}

void drawBigDigit(int startCol, int digit) {
  if (digit < 0 || digit > 9) digit = 0;
  for (int r = 0; r < 4; r++) {
    lcd.setCursor(startCol, r);
    for (int c = 0; c < 3; c++) {
      uint8_t cell = BIG_DIGITS[digit][r][c];
      if (cell == SPACE_C) {
        lcd.print(' ');
      } else {
        lcd.write(cell);
      }
    }
  }
}

void drawDecimalPoint(int col) {
  lcd.setCursor(col, 0); lcd.print(' ');
  lcd.setCursor(col, 1); lcd.print(' ');
  lcd.setCursor(col, 2); lcd.print(' ');
  lcd.setCursor(col, 3); lcd.write(IDX_DOT);
}

void clearBigArea(int startCol, int width) {
  for (int r = 0; r < 4; r++) {
    lcd.setCursor(startCol, r);
    for (int i = 0; i < width; i++) lcd.print(' ');
  }
}

// Fits XX.X cleanly in cols 0..10 (tens: 0..2, gap: 3, ones: 4..6, dot: 7, tenths: 8..10)
void drawLargeTemperature(float temp) {
  char buf[10];
  dtostrf(temp, 0, 1, buf);
  String s(buf);
  s.trim();

  int dotIdx = s.indexOf('.');
  String intPart = (dotIdx >= 0) ? s.substring(0, dotIdx) : s;
  int tenths = (dotIdx >= 0 && dotIdx + 1 < (int)s.length()) ? (s.charAt(dotIdx + 1) - '0') : 0;

  clearBigArea(0, 14);

  int startIdx = (intPart.length() > 2) ? (intPart.length() - 2) : 0;
  String twoDigits = intPart.substring(startIdx);
  if (twoDigits.length() == 1) {
    twoDigits = "0" + twoDigits;
  }

  drawBigDigit(0, twoDigits.charAt(0) - '0');
  drawBigDigit(4, twoDigits.charAt(1) - '0');
  drawDecimalPoint(7);
  drawBigDigit(8, tenths);

  // Place °C close to the temperature on row 3, cols 11..12
  lcd.setCursor(12, 3);
  lcd.write((uint8_t)223);  // Standard HD44780 degree symbol (°)
  lcd.print('C');
}

// Right-aligns text inside [startCol .. startCol + width - 1]
void drawTopRightHumidity(float hum) {
  String label = "H:" + String(hum, 1) + "%";
  const int startCol = 12;
  const int width = 8; // cols 12..19
  int len = label.length();
  if (len > width) {
    label = label.substring(len - width);
    len = width;
  }
  int pad = width - len;

  lcd.setCursor(startCol, 0);
  for (int i = 0; i < pad; i++) lcd.print(' ');
  lcd.print(label);
}

void printPadded(int col, int row, const String &s, int width) {
  lcd.setCursor(col, row);
  lcd.print(s);
  for (int i = s.length(); i < width; i++) lcd.print(' ');
}

void setup() {
  Serial.begin(115200);

  Wire.begin(LCD_SDA, LCD_SCL);
  lcd.init();
  lcd.backlight();
  initCustomChars();
  lcd.clear();
  lcd.print("Initializing...");

  Wire1.begin(SHT_SDA, SHT_SCL);
  sht31 = Adafruit_SHT31(&Wire1);
  if (!sht31.begin(0x44)) {
    lcd.clear();
    lcd.print("SHT31 Error!");
    while (1);
  }

  lcd.clear();
  lastDrawnTemp = -999.0f;
  lastDrawnHum  = -999.0f;
  currentMood   = MOOD_UNKNOWN;
  drawLargeSmiley(17, 2, MOOD_HAPPY);
}

void loop() {
  float temp = sht31.readTemperature();
  float hum  = sht31.readHumidity();

  if (isnan(temp) || isnan(hum)) {
    printPadded(0, 1, "Sensor Error!", 11);
    printPadded(0, 2, "Check SHT31", 11);
    delay(2000);
    return;
  }

  if (temp < minTemp) minTemp = temp;
  if (temp > maxTemp) maxTemp = temp;
  if (hum  < minHum)  minHum  = hum;
  if (hum  > maxHum)  maxHum  = hum;

  float dew = computeDewPoint(temp, hum);
  float hi  = computeHeatIndex(temp, hum);
  MoodState mood = evaluateKeralaComfort(temp, hum, hi);

  unsigned long now = millis();
  bool tempChanged     = (lastDrawnTemp < -900.0f) || (fabs(temp - lastDrawnTemp) >= TEMP_CHANGE_THRESHOLD);
  bool humChanged      = (lastDrawnHum  < -900.0f) || (fabs(hum  - lastDrawnHum)  >= HUM_CHANGE_THRESHOLD);
  bool intervalElapsed = (now - lastUpdateMs) >= UPDATE_INTERVAL_MS;

  if (tempChanged || humChanged || intervalElapsed) {
    if (tempChanged || intervalElapsed) {
      drawLargeTemperature(temp);
      lastDrawnTemp = temp;
    }
    if (humChanged || tempChanged || intervalElapsed) {
      drawTopRightHumidity(hum);
      lastDrawnHum = hum;
    }
    drawLargeSmiley(17, 2, mood);
    lastUpdateMs = now;
  }

  Serial.printf("T: %.1fC (%.1f..%.1f) | H: %.1f%% (%d..%d%%) | Dew: %.1fC | HI: %.1fC | Mood: %d\n",
                temp, minTemp, maxTemp, hum, (int)minHum, (int)maxHum, dew, hi, (int)mood);

  delay(1000);
}
