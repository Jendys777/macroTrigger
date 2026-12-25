#include <Adafruit_NeoPixel.h>
#include <Wire.h>
#include <HID-Project.h>
#include <EEPROM.h>
#include <avr/pgmspace.h>

// --- NeoPixel Setup ---
#define LED_PIN           A3
#define LED_COUNT         13
#define BUTTON_B_LED      10
#define LED_COLOR_MIN     2
#define LED_COLOR_MAX     9
#define LED_COLOR_RAINBOW 9
Adafruit_NeoPixel strip(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);

// --- OLED SSD1306 Setup (bez Adafruit_SSD1306 / Adafruit_GFX, 0 B trvalé SRAM) ---
#define SCREEN_WIDTH 128
#define OLED_ADDR    0x3C

// --- Keypad Setup (4x3 matice, stejné piny a high-Z skenování jako Keypad.h) ---
static const uint8_t rowPins[4] = { 15, 14, 16, 10 };
static const uint8_t colPins[3] = { A2, A1, A0 };
static const char keyMap[4][3] PROGMEM = {
  { '1', '2', 'A' },
  { '3', '4', 'B' },
  { '5', '6', 'C' },
  { '7', '8', 'D' }
};

// --- Encoder Setup ---
#define ENCODER_CLK 7
#define ENCODER_DT  6
#define ENCODER_SW  5

// Gray-code tabulka shodná s knihovnou Encoder (pin1=CLK, pin2=DT)
static const int8_t encTable[16] PROGMEM = {
   0,  1, -1,  2,
  -1,  0, -2,  1,
   1, -2,  0, -1,
   2, -1,  1,  0
};
static volatile uint8_t encState = 0;
static volatile int8_t encAccum = 0;
static bool lastButtonState = HIGH;
static uint32_t lastEncBtnTime = 0;

// --- Timers & Press Counters ---
static uint16_t lastKeyScan = 0;
static const uint16_t KEY_SCAN_INTERVAL = 20;
static const uint16_t RAINBOW_INTERVAL = 20; // ~50 FPS pro plynulý přechod
static const uint16_t RAINBOW_STEP = 256;    // ~5,1 s na celý kruh 360°
static uint16_t lastRainbowUpdate = 0;
static uint16_t rainbowHue = 0;
static uint32_t lastBPressTime = 0;
static uint32_t lastMPressTime = 0;
static const uint16_t DOUBLE_PRESS_INTERVAL = 500;
static uint8_t bPressCount = 0;
static uint8_t mPressCount = 0;
static uint16_t prevKeyMask = 0;

// --- State ---
static bool bToggleState = false;
static bool rightRowWhite = true; // true = pravá řada (8..12) bílá, false = podle barvy/rainbow
static bool needDisplayUpdate = true;
static bool needLedUpdate = true;

// EEPROM adresy (0 = mode, 5 = LED, 10 = bright, 12 = rightRowWhite)
#define EEPROM_ADDR_MODE      0
#define EEPROM_ADDR_LED       5
#define EEPROM_ADDR_BRIGHT    10
#define EEPROM_ADDR_RIGHT_ROW 12

static uint8_t mode = 1;
static uint8_t menu = 0;
static uint8_t LED = 2;
static uint8_t bright = 100;

// Poslední spuštěná makro funkce (2 B SRAM místo dynamického String)
static uint8_t lastFuncMode = 0;
static uint8_t lastFuncKey = 0;

// --- PROGMEM texty a tabulky ---
static const char strMode1[] PROGMEM = "Mode 1";
static const char strMode2[] PROGMEM = "Mode 2";
static const char strMode3[] PROGMEM = "Mode 3";
static const char strMode4[] PROGMEM = "Windows M";
static const char *const modeNames[4] PROGMEM = {
  strMode1, strMode2, strMode3, strMode4
};

static const char strWin1[] PROGMEM = "Show Desktop";
static const char strWin2[] PROGMEM = "Hard Delete";
static const char strWin3[] PROGMEM = "Clipboard";
static const char strWin4[] PROGMEM = "Task Mgr";
static const char strWin5[] PROGMEM = "Close Window";
static const char strWin6[] PROGMEM = "Lock PC";
static const char strWin7[] PROGMEM = "Desk Left";
static const char strWin8[] PROGMEM = "Desk Right";
static const char *const winFuncNames[8] PROGMEM = {
  strWin1, strWin2, strWin3, strWin4, strWin5, strWin6, strWin7, strWin8
};

// Pozice spodní lišty "1 2 3 W" podle aktivního režimu [mode-1][index]
static const uint8_t presetX[4][4] PROGMEM = {
  { 8, 47, 82, 113 },
  { 5, 41, 82, 113 },
  { 5, 38, 73, 113 },
  { 5, 38, 71, 105 }
};
static const char presetChars[4] PROGMEM = { '1', '2', '3', 'W' };

// Barvy pro LED = 2..8 jako 3bitová maska (bit2=R, bit1=G, bit0=B)
static const uint8_t ledColorMask[7] PROGMEM = { 7, 4, 6, 2, 3, 1, 5 };

// HID klávesy pro režimy 1–3
static const uint8_t fKeys[8] PROGMEM = {
  KEY_F15, KEY_F16, KEY_F17, KEY_F18, KEY_F19, KEY_F20, KEY_F21, KEY_F22
};

// HID zkratky pro režim 4 (Windows M)
struct WinShortcut {
  uint8_t mod1;
  uint8_t mod2;
  uint8_t key;
};
static const WinShortcut winShortcuts[8] PROGMEM = {
  { KEY_LEFT_GUI,  KEY_RESERVED,   KEY_D           }, // 1: Ukaž plochu (Win + D)
  { KEY_LEFT_SHIFT, KEY_RESERVED,  KEY_DELETE      }, // 2: Trvalé smazání (Shift + Del)
  { KEY_LEFT_GUI,  KEY_RESERVED,   KEY_V           }, // 3: Historie schránky (Win + V)
  { KEY_LEFT_CTRL, KEY_LEFT_SHIFT, KEY_ESC         }, // 4: Správce úloh (Ctrl + Shift + Esc)
  { KEY_LEFT_ALT,  KEY_RESERVED,   KEY_F4          }, // 5: Zavřít okno (Alt + F4)
  { KEY_LEFT_GUI,  KEY_RESERVED,   KEY_L           }, // 6: Zámek PC (Win + L)
  { KEY_LEFT_CTRL, KEY_LEFT_GUI,   KEY_LEFT_ARROW  }, // 7: Plocha vlevo (Ctrl + Win + Left)
  { KEY_LEFT_CTRL, KEY_LEFT_GUI,   KEY_RIGHT_ARROW }  // 8: Plocha vpravo (Ctrl + Win + Right)
};

// SSD1306 inicializace 128x64 (SWITCHCAPVCC, Page Addressing Mode)
static const uint8_t oledInitSeq[] PROGMEM = {
  0xAE,       // Display OFF
  0xD5, 0x80, // Clock divide ratio
  0xA8, 0x3F, // Multiplex ratio 64-1
  0xD3, 0x00, // Display offset 0
  0x40,       // Start line 0
  0x8D, 0x14, // Charge pump ON (SWITCHCAPVCC)
  0x20, 0x02, // Page addressing mode
  0xA1,       // Segment remap
  0xC8,       // COM scan decrement
  0xDA, 0x12, // COM pins (128x64)
  0x81, 0xCF, // Contrast (128x64 SWITCHCAPVCC)
  0xD9, 0xF1, // Pre-charge period (SWITCHCAPVCC)
  0xDB, 0x40, // VCOM detect
  0xA4,       // Display all on resume
  0xA6,       // Normal display
  0x2E,       // Deactivate scroll
  0xAF        // Display ON
};

// Standardní Adafruit_GFX 5x7 font pouze pro tisknutelné ASCII znaky 0x20..0x7E (475 B)
static const uint8_t font5x7[] PROGMEM = {
  0x00, 0x00, 0x00, 0x00, 0x00, // 0x20 ' '
  0x00, 0x00, 0x5F, 0x00, 0x00, // 0x21 '!'
  0x00, 0x07, 0x00, 0x07, 0x00, // 0x22 '"'
  0x14, 0x7F, 0x14, 0x7F, 0x14, // 0x23 '#'
  0x24, 0x2A, 0x7F, 0x2A, 0x12, // 0x24 '$'
  0x23, 0x13, 0x08, 0x64, 0x62, // 0x25 '%'
  0x36, 0x49, 0x56, 0x20, 0x50, // 0x26 '&'
  0x00, 0x08, 0x07, 0x03, 0x00, // 0x27 '''
  0x00, 0x1C, 0x22, 0x41, 0x00, // 0x28 '('
  0x00, 0x41, 0x22, 0x1C, 0x00, // 0x29 ')'
  0x2A, 0x1C, 0x7F, 0x1C, 0x2A, // 0x2A '*'
  0x08, 0x08, 0x3E, 0x08, 0x08, // 0x2B '+'
  0x00, 0x80, 0x70, 0x30, 0x00, // 0x2C ','
  0x08, 0x08, 0x08, 0x08, 0x08, // 0x2D '-'
  0x00, 0x00, 0x60, 0x60, 0x00, // 0x2E '.'
  0x20, 0x10, 0x08, 0x04, 0x02, // 0x2F '/'
  0x3E, 0x51, 0x49, 0x45, 0x3E, // 0x30 '0'
  0x00, 0x42, 0x7F, 0x40, 0x00, // 0x31 '1'
  0x72, 0x49, 0x49, 0x49, 0x46, // 0x32 '2'
  0x21, 0x41, 0x49, 0x4D, 0x33, // 0x33 '3'
  0x18, 0x14, 0x12, 0x7F, 0x10, // 0x34 '4'
  0x27, 0x45, 0x45, 0x45, 0x39, // 0x35 '5'
  0x3C, 0x4A, 0x49, 0x49, 0x31, // 0x36 '6'
  0x41, 0x21, 0x11, 0x09, 0x07, // 0x37 '7'
  0x36, 0x49, 0x49, 0x49, 0x36, // 0x38 '8'
  0x46, 0x49, 0x49, 0x29, 0x1E, // 0x39 '9'
  0x00, 0x00, 0x14, 0x00, 0x00, // 0x3A ':'
  0x00, 0x40, 0x34, 0x00, 0x00, // 0x3B ';'
  0x00, 0x08, 0x14, 0x22, 0x41, // 0x3C '<'
  0x14, 0x14, 0x14, 0x14, 0x14, // 0x3D '='
  0x00, 0x41, 0x22, 0x14, 0x08, // 0x3E '>'
  0x02, 0x01, 0x59, 0x09, 0x06, // 0x3F '?'
  0x3E, 0x41, 0x5D, 0x59, 0x4E, // 0x40 '@'
  0x7C, 0x12, 0x11, 0x12, 0x7C, // 0x41 'A'
  0x7F, 0x49, 0x49, 0x49, 0x36, // 0x42 'B'
  0x3E, 0x41, 0x41, 0x41, 0x22, // 0x43 'C'
  0x7F, 0x41, 0x41, 0x41, 0x3E, // 0x44 'D'
  0x7F, 0x49, 0x49, 0x49, 0x41, // 0x45 'E'
  0x7F, 0x09, 0x09, 0x09, 0x01, // 0x46 'F'
  0x3E, 0x41, 0x41, 0x51, 0x73, // 0x47 'G'
  0x7F, 0x08, 0x08, 0x08, 0x7F, // 0x48 'H'
  0x00, 0x41, 0x7F, 0x41, 0x00, // 0x49 'I'
  0x20, 0x40, 0x41, 0x3F, 0x01, // 0x4A 'J'
  0x7F, 0x08, 0x14, 0x22, 0x41, // 0x4B 'K'
  0x7F, 0x40, 0x40, 0x40, 0x40, // 0x4C 'L'
  0x7F, 0x02, 0x1C, 0x02, 0x7F, // 0x4D 'M'
  0x7F, 0x04, 0x08, 0x10, 0x7F, // 0x4E 'N'
  0x3E, 0x41, 0x41, 0x41, 0x3E, // 0x4F 'O'
  0x7F, 0x09, 0x09, 0x09, 0x06, // 0x50 'P'
  0x3E, 0x41, 0x51, 0x21, 0x5E, // 0x51 'Q'
  0x7F, 0x09, 0x19, 0x29, 0x46, // 0x52 'R'
  0x26, 0x49, 0x49, 0x49, 0x32, // 0x53 'S'
  0x03, 0x01, 0x7F, 0x01, 0x03, // 0x54 'T'
  0x3F, 0x40, 0x40, 0x40, 0x3F, // 0x55 'U'
  0x1F, 0x20, 0x40, 0x20, 0x1F, // 0x56 'V'
  0x3F, 0x40, 0x38, 0x40, 0x3F, // 0x57 'W'
  0x63, 0x14, 0x08, 0x14, 0x63, // 0x58 'X'
  0x03, 0x04, 0x78, 0x04, 0x03, // 0x59 'Y'
  0x61, 0x59, 0x49, 0x4D, 0x43, // 0x5A 'Z'
  0x00, 0x7F, 0x41, 0x41, 0x41, // 0x5B '['
  0x02, 0x04, 0x08, 0x10, 0x20, // 0x5C '\'
  0x00, 0x41, 0x41, 0x41, 0x7F, // 0x5D ']'
  0x04, 0x02, 0x01, 0x02, 0x04, // 0x5E '^'
  0x40, 0x40, 0x40, 0x40, 0x40, // 0x5F '_'
  0x00, 0x03, 0x07, 0x08, 0x00, // 0x60 '`'
  0x20, 0x54, 0x54, 0x78, 0x40, // 0x61 'a'
  0x7F, 0x28, 0x44, 0x44, 0x38, // 0x62 'b'
  0x38, 0x44, 0x44, 0x44, 0x28, // 0x63 'c'
  0x38, 0x44, 0x44, 0x28, 0x7F, // 0x64 'd'
  0x38, 0x54, 0x54, 0x54, 0x18, // 0x65 'e'
  0x00, 0x08, 0x7E, 0x09, 0x02, // 0x66 'f'
  0x18, 0xA4, 0xA4, 0x9C, 0x78, // 0x67 'g'
  0x7F, 0x08, 0x04, 0x04, 0x78, // 0x68 'h'
  0x00, 0x44, 0x7D, 0x40, 0x00, // 0x69 'i'
  0x20, 0x40, 0x40, 0x3D, 0x00, // 0x6A 'j'
  0x7F, 0x10, 0x28, 0x44, 0x00, // 0x6B 'k'
  0x00, 0x41, 0x7F, 0x40, 0x00, // 0x6C 'l'
  0x7C, 0x04, 0x78, 0x04, 0x78, // 0x6D 'm'
  0x7C, 0x08, 0x04, 0x04, 0x78, // 0x6E 'n'
  0x38, 0x44, 0x44, 0x44, 0x38, // 0x6F 'o'
  0xFC, 0x18, 0x24, 0x24, 0x18, // 0x70 'p'
  0x18, 0x24, 0x24, 0x18, 0xFC, // 0x71 'q'
  0x7C, 0x08, 0x04, 0x04, 0x08, // 0x72 'r'
  0x48, 0x54, 0x54, 0x54, 0x24, // 0x73 's'
  0x04, 0x04, 0x3F, 0x44, 0x24, // 0x74 't'
  0x3C, 0x40, 0x40, 0x20, 0x7C, // 0x75 'u'
  0x1C, 0x20, 0x40, 0x20, 0x1C, // 0x76 'v'
  0x3C, 0x40, 0x30, 0x40, 0x3C, // 0x77 'w'
  0x44, 0x28, 0x10, 0x28, 0x44, // 0x78 'x'
  0x4C, 0x90, 0x90, 0x90, 0x7C, // 0x79 'y'
  0x44, 0x64, 0x54, 0x4C, 0x44, // 0x7A 'z'
  0x00, 0x08, 0x36, 0x41, 0x00, // 0x7B '{'
  0x00, 0x00, 0x77, 0x00, 0x00, // 0x7C '|'
  0x00, 0x41, 0x36, 0x08, 0x00, // 0x7D '}'
  0x02, 0x01, 0x02, 0x04, 0x02  // 0x7E '~'
};

// --- Encoder helpers ---
static void encUpdate() {
  uint8_t s = encState & 0x03;
  if (digitalRead(ENCODER_CLK)) s |= 0x04;
  if (digitalRead(ENCODER_DT))  s |= 0x08;
  encAccum += (int8_t)pgm_read_byte(&encTable[s]);
  encState = (s >> 2);
}

static void encISR() {
  encUpdate();
}

static int8_t encReadStep() {
  int8_t step = 0;
  noInterrupts();
  encUpdate();
  if (encAccum >= 4) {
    step = 1;
    encAccum -= 4;
  } else if (encAccum <= -4) {
    step = -1;
    encAccum += 4;
  }
  interrupts();
  return step;
}

// --- OLED page-buffered driver ---
static void oledInit() {
  Wire.begin();
#ifdef WIRE_HAS_TIMEOUT
  Wire.setWireTimeout(25000, true);
#endif
  Wire.setClock(400000UL);
  Wire.beginTransmission(OLED_ADDR);
  Wire.write(0x00);
  for (uint8_t i = 0; i < sizeof(oledInitSeq); i++) {
    Wire.write(pgm_read_byte(&oledInitSeq[i]));
  }
  Wire.endTransmission();
  Wire.setClock(100000UL);
}

static void oledDrawChar(uint8_t *buf, uint8_t pageY, int16_t x, int16_t y,
                         uint8_t size, char c) {
  if (c < 0x20 || c > 0x7E) return;
  if (y + (int16_t)(8 * size) <= (int16_t)pageY || y >= (int16_t)(pageY + 8)) {
    return;
  }
  const uint8_t *glyph = &font5x7[(uint16_t)(c - 0x20) * 5];
  for (uint8_t col = 0; col < 5; col++) {
    uint8_t bits = pgm_read_byte(glyph + col);
    for (uint8_t row = 0; row < 8; row++, bits >>= 1) {
      if (!(bits & 1)) continue;
      int16_t py0 = y + (int16_t)(row * size);
      int16_t py1 = py0 + size;
      if (py1 <= (int16_t)pageY || py0 >= (int16_t)(pageY + 8)) continue;
      int16_t lo = (py0 > (int16_t)pageY) ? (py0 - (int16_t)pageY) : 0;
      int16_t hi = (py1 < (int16_t)(pageY + 8)) ? (py1 - (int16_t)pageY) : 8;
      uint8_t mask = 0;
      for (int16_t b = lo; b < hi; b++) {
        mask |= (uint8_t)(1U << b);
      }
      int16_t px0 = x + (int16_t)(col * size);
      for (uint8_t sx = 0; sx < size; sx++) {
        int16_t px = px0 + sx;
        if (px >= 0 && px < SCREEN_WIDTH) {
          buf[px] |= mask;
        }
      }
    }
  }
}

static void oledDrawTextP(uint8_t *buf, uint8_t pageY, int16_t x, int16_t y,
                          uint8_t size, const char *pStr) {
  if (y + (int16_t)(8 * size) <= (int16_t)pageY || y >= (int16_t)(pageY + 8)) {
    return;
  }
  char c;
  while ((c = (char)pgm_read_byte(pStr++)) != '\0') {
    oledDrawChar(buf, pageY, x, y, size, c);
    x += (int16_t)(6 * size);
  }
}

static void oledRender(bool isSplash) {
  uint8_t pageBuf[SCREEN_WIDTH];
  Wire.setClock(400000UL);
  for (uint8_t page = 0; page < 8; page++) {
    memset(pageBuf, 0, sizeof(pageBuf));
    uint8_t pageY = (uint8_t)(page * 8);

    if (isSplash) {
      oledDrawTextP(pageBuf, pageY, 35, 8, 2, PSTR("macro"));
      oledDrawTextP(pageBuf, pageY, 23, 28, 2, PSTR("Trigger"));
      oledDrawTextP(pageBuf, pageY, 16, 54, 1, PSTR("By: Jendys & KNC"));
    } else if (menu == 2) {
      oledDrawTextP(pageBuf, pageY, 33, 32, 1, PSTR("LED Editor"));
    } else {
      if (menu == 0) {
        if (lastFuncMode == 4) {
          oledDrawTextP(pageBuf, pageY, 6, 17, 1,
                        (const char *)pgm_read_ptr(&winFuncNames[lastFuncKey]));
        } else if (lastFuncMode >= 1) {
          oledDrawTextP(pageBuf, pageY, 6, 17, 1, PSTR("Function "));
          oledDrawChar(pageBuf, pageY, 6 + 9 * 6, 17, 1, (char)('1' + lastFuncKey));
        }
      } else { // menu == 1
        oledDrawTextP(pageBuf, pageY, 33, 2, 1, PSTR("Select MODE"));
        oledDrawTextP(pageBuf, pageY, 4, 20, 1,
                      (const char *)pgm_read_ptr(&modeNames[mode - 1]));
      }

      // Spodní lišta presetů: 1 2 3 W
      for (uint8_t i = 0; i < 4; i++) {
        bool sel = (mode == (uint8_t)(i + 1));
        uint8_t px = pgm_read_byte(&presetX[mode - 1][i]);
        uint8_t py = sel ? (i == 0 ? 41 : 39) : 48;
        uint8_t sz = sel ? 3 : 2;
        char ch = (char)pgm_read_byte(&presetChars[i]);
        oledDrawChar(pageBuf, pageY, px, py, sz, ch);
      }
    }

    Wire.beginTransmission(OLED_ADDR);
    Wire.write(0x00);
    Wire.write((uint8_t)(0xB0 | page));
    Wire.write(0x00);
    Wire.write(0x10);
    Wire.endTransmission();

    for (uint8_t col = 0; col < SCREEN_WIDTH; col += 16) {
      Wire.beginTransmission(OLED_ADDR);
      Wire.write(0x40);
      Wire.write(&pageBuf[col], 16);
      Wire.endTransmission();
    }
  }
  Wire.setClock(100000UL);
}

// --- Keypad scanner (elektricky shodný s Keypad.h: row INPUT_PULLUP, col LOW / INPUT) ---
static char scanKeypad() {
  uint16_t curMask = 0;
  char pressed = 0;

  for (uint8_t c = 0; c < 3; c++) {
    pinMode(colPins[c], OUTPUT);
    digitalWrite(colPins[c], LOW);
    for (uint8_t r = 0; r < 4; r++) {
      if (digitalRead(rowPins[r]) == LOW) {
        uint8_t idx = (uint8_t)(r * 3 + c);
        curMask |= (uint16_t)(1U << idx);
        if (!pressed && !(prevKeyMask & (1U << idx))) {
          pressed = (char)pgm_read_byte(&keyMap[r][c]);
        }
      }
    }
    digitalWrite(colPins[c], HIGH);
    pinMode(colPins[c], INPUT);
  }

  prevKeyMask = curMask;
  return pressed;
}

// --- NeoPixel update ---
static void setColor(uint8_t colorIdx) {
  uint32_t c1 = strip.Color(255, 255, 255);

  if (colorIdx == LED_COLOR_RAINBOW) {
    uint8_t rainbowCount = rightRowWhite ? 8 : LED_COUNT;
    uint16_t hueStep = rightRowWhite ? 8192U : 5041U;
    for (uint8_t i = 0; i < rainbowCount; i++) {
      uint16_t pixelHue = (uint16_t)(rainbowHue - (uint16_t)i * hueStep);
      strip.setPixelColor(i, strip.gamma32(strip.ColorHSV(pixelHue)));
    }
    for (uint8_t i = rainbowCount; i < LED_COUNT; i++) {
      strip.setPixelColor(i, c1);
    }
  } else {
    uint8_t mask = (colorIdx >= LED_COLOR_MIN && colorIdx <= 8)
                       ? pgm_read_byte(&ledColorMask[colorIdx - LED_COLOR_MIN])
                       : 7;
    uint32_t c2 = strip.Color((mask & 4) ? 255 : 0,
                              (mask & 2) ? 255 : 0,
                              (mask & 1) ? 255 : 0);

    for (uint8_t i = 0; i < LED_COUNT; i++) {
      strip.setPixelColor(i, (!rightRowWhite || i < 8) ? c2 : c1);
    }
  }
  if (bToggleState) {
    strip.setPixelColor(BUTTON_B_LED, strip.Color(255, 0, 0));
  }
  strip.show();
}

// --- Control keys A, B, C, D ---
static void handleControlKeys(char key) {
  uint32_t now = millis();
  switch (key) {
    case 'A': {
      if (now - lastMPressTime < DOUBLE_PRESS_INTERVAL) mPressCount++;
      else mPressCount = 1;
      lastMPressTime = now;

      if (mPressCount == 1 && menu == 0) {
        menu = 1;
      } else if (mPressCount == 2 && menu == 1) {
        menu = 2;
        mPressCount = 0;
      } else if (menu >= 1) {
        menu = 0;
        mPressCount = 0;
      }
      needDisplayUpdate = true;
      break;
    }
    case 'B': {
      if (now - lastBPressTime < DOUBLE_PRESS_INTERVAL) bPressCount++;
      else bPressCount = 1;
      lastBPressTime = now;

      if (bPressCount == 1) {
        BootKeyboard.press(KEY_F13);
        delay(10);
        BootKeyboard.release(KEY_F13);
        bToggleState = !bToggleState;
        needLedUpdate = true;
      } else if (bPressCount == 2) {
        BootKeyboard.press(KEY_F14);
        delay(10);
        BootKeyboard.release(KEY_F14);
        bPressCount = 0;
      }
      break;
    }
    case 'C': {
      if (menu == 2) {
        if (++LED > LED_COLOR_MAX) LED = LED_COLOR_MIN;
        if (LED == LED_COLOR_RAINBOW) lastRainbowUpdate = (uint16_t)now;
        EEPROM.update(EEPROM_ADDR_LED, LED);
        needLedUpdate = true;
      } else {
        Consumer.write(MEDIA_NEXT);
      }
      break;
    }
    case 'D': {
      if (menu == 2) {
        if (--LED < LED_COLOR_MIN) LED = LED_COLOR_MAX;
        if (LED == LED_COLOR_RAINBOW) lastRainbowUpdate = (uint16_t)now;
        EEPROM.update(EEPROM_ADDR_LED, LED);
        needLedUpdate = true;
      } else {
        Consumer.write(MEDIA_PREVIOUS);
      }
      break;
    }
  }
}

// --- Macro & control key dispatch ---
static void keyPress(char key) {
  if (key >= 'A' && key <= 'D') {
    handleControlKeys(key);
    return;
  }

  uint8_t keyNum = (uint8_t)(key - '1');
  if (keyNum > 7) return;

  if (mode == 4) {
    uint8_t mod1 = pgm_read_byte(&winShortcuts[keyNum].mod1);
    uint8_t mod2 = pgm_read_byte(&winShortcuts[keyNum].mod2);
    uint8_t kc   = pgm_read_byte(&winShortcuts[keyNum].key);
    if (mod1 != KEY_RESERVED) BootKeyboard.press((KeyboardKeycode)mod1);
    if (mod2 != KEY_RESERVED) BootKeyboard.press((KeyboardKeycode)mod2);
    BootKeyboard.press((KeyboardKeycode)kc);
  } else {
    if (mode == 2) {
      BootKeyboard.press(KEY_LEFT_CTRL);
    } else if (mode == 3) {
      BootKeyboard.press(KEY_LEFT_CTRL);
      BootKeyboard.press(KEY_LEFT_ALT);
    }
    BootKeyboard.press((KeyboardKeycode)pgm_read_byte(&fKeys[keyNum]));
  }

  lastFuncMode = mode;
  lastFuncKey = keyNum;
  if (menu == 0) needDisplayUpdate = true;

  delay(20);
  BootKeyboard.releaseAll();
}

void setup() {
  // --- NOUZOVÝ REŽIM PRO NAHRÁVÁNÍ KÓDU ---
  // Pokud držíš zmáčknuté tlačítko enkodéru při zapojení do USB,
  // macropad svítí oranžově a zastaví se, aby šlo normálně nahrávat.
  pinMode(ENCODER_SW, INPUT_PULLUP);
  if (digitalRead(ENCODER_SW) == LOW) {
    strip.begin();
    strip.setBrightness(50);
    uint32_t orange = strip.Color(255, 100, 0);
    for (uint8_t i = 0; i < LED_COUNT; i++) {
      strip.setPixelColor(i, orange);
    }
    strip.show();
    while (true) {
      // Nekonečná smyčka - procesor drží prázdnou USB linku připravenou pro flash.
    }
  }
  // --- KONEC NOUZOVÉHO REŽIMU ---

  // Inicializace pinů matice klávesnice
  for (uint8_t r = 0; r < 4; r++) pinMode(rowPins[r], INPUT_PULLUP);
  for (uint8_t c = 0; c < 3; c++) pinMode(colPins[c], INPUT);

  // Inicializace enkodéru (stejné ustálení RC jako v Encoder.h)
  pinMode(ENCODER_CLK, INPUT_PULLUP);
  pinMode(ENCODER_DT, INPUT_PULLUP);
  delayMicroseconds(2000);
  uint8_t initState = 0;
  if (digitalRead(ENCODER_CLK)) initState |= 0x01;
  if (digitalRead(ENCODER_DT))  initState |= 0x02;
  encState = initState;
  attachInterrupt(digitalPinToInterrupt(ENCODER_CLK), encISR, CHANGE);

  // Načtení a validace EEPROM (ošetření prázdné 0xFF paměti)
  bright = EEPROM.read(EEPROM_ADDR_BRIGHT);
  if (bright > 250) bright = 100;

  strip.begin();
  strip.setBrightness(bright);
  strip.show();

  oledInit();
  BootKeyboard.begin();
  Consumer.begin();

  // Startovní obrazovka
  oledRender(true);

  // Startovní animace LED
  uint32_t red = strip.Color(255, 0, 0);
  for (uint8_t i = 0; i < LED_COUNT; i++) {
    strip.setPixelColor(i, red);
    strip.show();
    delay(100);
  }

  mode = EEPROM.read(EEPROM_ADDR_MODE);
  if (mode < 1 || mode > 4) mode = 1;

  LED = EEPROM.read(EEPROM_ADDR_LED);
  if (LED < LED_COLOR_MIN || LED > LED_COLOR_MAX) LED = LED_COLOR_MIN;
  rightRowWhite = (EEPROM.read(EEPROM_ADDR_RIGHT_ROW) != 0);
  lastRainbowUpdate = (uint16_t)millis();
}

void loop() {
  uint32_t currentMillis = millis();

  // Kontrola matice klávesnice v intervalu
  if ((uint16_t)((uint16_t)currentMillis - lastKeyScan) >= KEY_SCAN_INTERVAL) {
    lastKeyScan = (uint16_t)currentMillis;
    char key = scanKeypad();
    if (key) {
      keyPress(key);
    }
  }

  // Enkodér
  int8_t encDiff = encReadStep();

  // Tlačítko enkodéru (neblokující debounce, aktualizuje stav ve všech menu)
  bool buttonState = digitalRead(ENCODER_SW);
  if (buttonState == LOW && lastButtonState == HIGH &&
      (currentMillis - lastEncBtnTime >= 200)) {
    if (menu == 0) {
      lastEncBtnTime = currentMillis;
      Consumer.write(MEDIA_PLAY_PAUSE);
    } else if (menu == 2) {
      lastEncBtnTime = currentMillis;
      rightRowWhite = !rightRowWhite;
      EEPROM.update(EEPROM_ADDR_RIGHT_ROW, rightRowWhite ? 1 : 0);
      needLedUpdate = true;
    }
  }
  lastButtonState = buttonState;

  if (encDiff != 0) {
    switch (menu) {
      case 0:
        Consumer.write(encDiff > 0 ? MEDIA_VOLUME_UP : MEDIA_VOLUME_DOWN);
        break;
      case 1: {
        uint8_t newMode = mode;
        if (encDiff > 0 && mode < 4) newMode = (uint8_t)(mode + 1);
        else if (encDiff < 0 && mode > 1) newMode = (uint8_t)(mode - 1);
        if (newMode != mode) {
          mode = newMode;
          EEPROM.update(EEPROM_ADDR_MODE, mode);
          needDisplayUpdate = true;
        }
        break;
      }
      case 2: {
        uint8_t newBright = bright;
        if (encDiff > 0) newBright = (bright <= 240) ? (uint8_t)(bright + 10) : 250;
        else newBright = (bright >= 10) ? (uint8_t)(bright - 10) : 0;
        if (newBright != bright) {
          bright = newBright;
          strip.setBrightness(bright);
          EEPROM.update(EEPROM_ADDR_BRIGHT, bright);
          needLedUpdate = true;
        }
        break;
      }
    }
  }

  // Plynulá rainbow vlna (běží pouze pokud je vybrán režim LED_COLOR_RAINBOW)
  if (LED == LED_COLOR_RAINBOW &&
      (uint16_t)((uint16_t)currentMillis - lastRainbowUpdate) >= RAINBOW_INTERVAL) {
    lastRainbowUpdate = (uint16_t)currentMillis;
    rainbowHue += RAINBOW_STEP;
    needLedUpdate = true;
  }

  // Překreslení pouze při změně stavu (šetrné k I2C i přerušením)
  if (needLedUpdate) {
    needLedUpdate = false;
    setColor(LED);
  }
  if (needDisplayUpdate) {
    needDisplayUpdate = false;
    oledRender(false);
  }
}
