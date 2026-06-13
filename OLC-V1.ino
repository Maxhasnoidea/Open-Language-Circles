/*
 * Complete Hardware Test with Bluetooth
 * Feather nRF52840 + OLED + DRV2605L + Buttons + BLE
 * 
 * Control via:
 * - Physical buttons (A, B, C)
 * - Bluetooth commands (A, B, C)
 * - Button C plays animation
 */

#include <Wire.h>
#include <Adafruit_SH110X.h>
#include <Adafruit_DRV2605.h>
#include <bluefruit.h>

// Display
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define I2C_ADDR_OLED 0x3C
Adafruit_SH1107 display(SCREEN_HEIGHT, SCREEN_WIDTH, &Wire);

// Motor Driver
#define I2C_ADDR_MOTOR 0x5A
Adafruit_DRV2605 drv;

// Button pins
#define BTN_A_PIN 9
#define BTN_B_PIN 6
#define BTN_C_PIN 5

// Vibration patterns
const uint8_t PATTERN_A = 1;      // Sharp click
const uint8_t PATTERN_B = 2;      // Double tap
const uint8_t PATTERN_C = 6;      // Buzz

// Glow effect variables
bool glowing = false;
uint32_t glow_start_time = 0;
const uint32_t glow_duration = 3000;  // 3 second breathing effect

// Language preferences — shown on idle screen and broadcast over BLE for matching
char LANGUAGE_PREF[3]  = "DE";  // language you speak  — change to "EN", "ES", "FR", etc.
char LANGUAGE_LEARN[3] = "EN";  // language you want to learn

// Ripple animation variables
bool radarActive = false;
uint32_t radarStartTime = 0;
const int RIPPLE_COUNT = 3;
const float RIPPLE_MAX_R = 72.0;
float RIPPLE_SPEED = 0.03;  // pixels per millisecond — increase for faster, decrease for slower
float rippleR[3];
uint32_t rippleLastFrame = 0;

// Match / proximity animation
// Driven automatically by BLE RSSI: -30 dBm = touching, -100 dBm = far apart
// Manual override: send "M" to start, "X" to stop (useful when only one device available)
bool matchActive = false;
float matchDistance = 100.0;        // 0 = dots touching, 100 = max apart
bool matchMoment = false;           // true once dots have met at center
uint32_t matchMomentTime = 0;
const float MATCH_THRESHOLD = 20.0;
uint32_t lastMatchSeen = 0;
const uint32_t MATCH_TIMEOUT = 5000;  // stop match mode after 5s without a signal

bool matchAutoAnimate = false;      // true when started manually — dots drift toward center
float MATCH_DEMO_SPEED = 0.015;     // distance % per ms — lower = slower (100→0 in ~6.5 s)
uint32_t matchAnimLastFrame = 0;

float inwardR[3];                   // radii for inward ripple at match moment
uint32_t inwardLastFrame = 0;

// Button pins (using INPUT_PULLUP mode)
#define BUTTON_A 9
#define BUTTON_B 6
#define BUTTON_C 5

// Button state tracking
bool btnA_pressed = false;
bool btnB_pressed = false;
bool btnC_pressed = false;

// State tracking
uint32_t lastUpdate = 0;
char lastCommand = ' ';
uint32_t lastCommandTime = 0;
bool ble_connected = false;

// Phone distance mode — button C when connected tracks RSSI to the phone
bool phoneDistanceMode = false;
uint32_t lastRSSIPoll = 0;
const uint32_t RSSI_POLL_INTERVAL = 200;

// Line buffers for multi-char commands (e.g. "P EN-DE")
char bleLineBuf[32];
uint8_t bleLineLen = 0;
char serialLineBuf[32];
uint8_t serialLineLen = 0;

// BLE UART for communication
BLEUart bleuart;

// Called for every advertising packet seen during scanning.
// Checks for a matching Feather-Haptic device with the same language preference,
// then maps RSSI to dot distance. -30 dBm = touching (0%), -100 dBm = far (100%).
void scan_callback(ble_gap_evt_adv_report_t* report) {
  uint8_t buf[8] = {0};
  uint8_t len = Bluefruit.Scanner.parseReportByType(
    report, BLE_GAP_AD_TYPE_MANUFACTURER_SPECIFIC_DATA, buf, sizeof(buf));

  // Manufacturer data layout: [0xFF][0xFF][lang0][lang1]
  // 0xFFFF is the OLC project identifier; lang bytes must match LANGUAGE_PREF
  if (len >= 4 && buf[0] == 0xFF && buf[1] == 0xFF &&
      buf[2] == LANGUAGE_PREF[0] && buf[3] == LANGUAGE_PREF[1]) {
    int8_t rssi = report->rssi;
    float dist = constrain(((float)(-rssi) - 30.0f) / 70.0f * 100.0f, 0.0f, 100.0f);
    lastMatchSeen = millis();
    setMatchDistance(dist);
  }

  Bluefruit.Scanner.resume();
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 2000) delay(100);
  delay(1000);
  
  Serial.println("\n\n========================================");
  Serial.println("HARDWARE TEST - BLUETOOTH + VIBRATION");
  Serial.println("========================================\n");
  
  // Initialize I2C
  Serial.println("Initializing I2C...");
  Wire.begin();
  Wire.setClock(100000);
  delay(500);
  
  // Initialize OLED
  Serial.println("Initializing OLED display...");
  if (!display.begin(I2C_ADDR_OLED)) {
    Serial.println("✗ OLED failed!");
    while(1);
  }
  display.setRotation(1);
  Serial.println("✓ OLED ready");
  
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SH110X_WHITE);
  display.setCursor(0, 0);
  display.println("Initializing BLE...");
  display.display();
  
  // Initialize Motor Driver
  Serial.println("Initializing DRV2605 motor driver...");
  if (!drv.begin()) {
    Serial.println("✗ Motor driver failed!");
    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("Motor driver");
    display.println("FAILED!");
    display.display();
    while(1);
  }
  Serial.println("✓ Motor driver ready");
  drv.selectLibrary(1);
  drv.setMode(DRV2605_MODE_INTTRIG);
  
  // Initialize buttons
  Serial.println("Initializing buttons...");
  pinMode(BTN_A_PIN, INPUT_PULLUP);
  pinMode(BTN_B_PIN, INPUT_PULLUP);
  pinMode(BTN_C_PIN, INPUT_PULLUP);
  Serial.println("✓ Buttons ready");
  
  // Initialize Bluetooth
  Serial.println("Initializing BLE...");
  Bluefruit.begin();
  Bluefruit.setTxPower(4);
  Bluefruit.setName("Feather-Haptic");
  
  // Setup BLE UART service
  bleuart.begin();
  
  // Start advertising
  startAdv();

  // Start BLE scanner — runs alongside advertising on nRF52840
  Bluefruit.Scanner.setRxCallback(scan_callback);
  Bluefruit.Scanner.setInterval(160, 80);  // 100 ms interval, 50 ms window
  Bluefruit.Scanner.useActiveScan(false);  // manufacturer data is in adv packet, passive is enough
  Bluefruit.Scanner.start(0);             // scan indefinitely
  Serial.println("✓ BLE scanner running");

  Serial.println("\n========================================");
  Serial.println("ALL SYSTEMS READY!");
  Serial.println("BLE Name: Feather-Haptic");
  Serial.println("Language: " + String(LANGUAGE_PREF));
  Serial.println("\nControl methods:");
  Serial.println("  Physical buttons: A, B, C");
  Serial.println("  Bluetooth: Send A, B, or C");
  Serial.println("  Serial: Type A, B, or C");
  Serial.println("  Match mode auto-triggers on nearby device");
  Serial.println("  Manual override: send M (start) or X (stop)");
  Serial.println("========================================\n");
}

void loop() {
  // Read buttons
  readButtons();

  // Auto-stop match mode if the other device went out of range
  if (matchActive && !matchMoment && millis() - lastMatchSeen > MATCH_TIMEOUT) {
    stopMatch();
  }

  // Phone distance mode: poll RSSI of connected phone and drive the dots
  if (phoneDistanceMode) {
    if (!Bluefruit.connected()) {
      stopMatch();
    } else if (millis() - lastRSSIPoll > RSSI_POLL_INTERVAL) {
      lastRSSIPoll = millis();
      int8_t rssi = 0;
      uint8_t ch_idx = 0;
      if (sd_ble_gap_rssi_get(Bluefruit.connHandle(), &rssi, &ch_idx) == NRF_SUCCESS && rssi != 0) {
        float dist = constrain(((float)(-rssi) - 30.0f) / 70.0f * 100.0f, 0.0f, 100.0f);
        setMatchDistance(dist);
      }
    }
  }

  // Handle animations — priority: match > glow > radar
  if (matchActive) {
    displayMatch();
  } else if (glowing) {
    displayGlow();
  } else if (radarActive) {
    displayRadar();
  }

  // Buffer BLE input line-by-line, process on newline
  while (bleuart.available()) {
    char c = (char)bleuart.read();
    if (c == '\n' || c == '\r') {
      if (bleLineLen > 0) {
        bleLineBuf[bleLineLen] = 0;
        Serial.print("BLE: "); Serial.println(bleLineBuf);
        processCommand(bleLineBuf);
        bleLineLen = 0;
      }
    } else if (bleLineLen < sizeof(bleLineBuf) - 1) {
      bleLineBuf[bleLineLen++] = c;
    }
  }

  // Buffer serial input line-by-line, process on newline
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (serialLineLen > 0) {
        serialLineBuf[serialLineLen] = 0;
        Serial.print("Serial: "); Serial.println(serialLineBuf);
        processCommand(serialLineBuf);
        serialLineLen = 0;
      }
    } else if (serialLineLen < sizeof(serialLineBuf) - 1) {
      serialLineBuf[serialLineLen++] = c;
    }
  }
  
  // Update display (suppressed when radar or glow is active)
  if (millis() - lastUpdate > 100) {
    if (!glowing && !radarActive && !matchActive) {
      updateDisplay();
    }
    lastUpdate = millis();
  }
  
  delay(10);
}

void processCommand(char* buf) {
  char cmd = toupper(buf[0]);
  lastCommand = cmd;
  lastCommandTime = millis();

  // "P XX-XX" — update language preferences (space after P, dash between codes)
  // First code = language you teach (gets circle), second = language you learn
  if (cmd == 'P' && strlen(buf) == 7 && buf[1] == ' ' && buf[4] == '-') {
    LANGUAGE_PREF[0]  = toupper(buf[2]); LANGUAGE_PREF[1]  = toupper(buf[3]); LANGUAGE_PREF[2]  = 0;
    LANGUAGE_LEARN[0] = toupper(buf[5]); LANGUAGE_LEARN[1] = toupper(buf[6]); LANGUAGE_LEARN[2] = 0;
    Serial.print("Preferences updated: ");
    Serial.print(LANGUAGE_PREF); Serial.print(" - "); Serial.println(LANGUAGE_LEARN);
    bleuart.print("Preferences: ");
    bleuart.print(LANGUAGE_PREF); bleuart.print(" - "); bleuart.println(LANGUAGE_LEARN);
    return;
  }

  // Single-char commands
  if (cmd == 'A') {
    triggerVibration(cmd);
    if (radarActive) stopRadar(); else startRadar();
  } else if (cmd == 'B') {
    if (radarActive) stopRadar();
    if (matchActive) stopMatch();
    triggerVibration(cmd);
  } else if (cmd == 'C') {
    if (radarActive) stopRadar();
    if (phoneDistanceMode) {
      stopMatch();
    } else {
      if (matchActive) stopMatch();
      phoneDistanceMode = true;
      startMatch();
      matchAutoAnimate = false;
      sd_ble_gap_rssi_start(Bluefruit.connHandle(), 0, 0);
    }
  } else if (cmd == 'M') {
    startMatch();
  } else if (cmd == 'X') {
    stopMatch();
  } else if (cmd == 'Z') {
    goToSleep();
  } else if (cmd >= '0' && cmd <= '9') {
    setMatchDistance((float)(cmd - '0') / 9.0 * 100.0);
  }
}

void goToSleep() {
  Serial.println("Going to deep sleep... Press button A to wake.");
  bleuart.print("Sleeping. Press button A to wake.\n");
  delay(200);  // let BLE finish transmitting

  stopRadar();
  stopMatch();
  glowing = false;
  display.clearDisplay();
  display.display();

  Bluefruit.Scanner.stop();
  Bluefruit.Advertising.stop();

  // Configure button A as wakeup source (PULLUP pin goes LOW on press)
  nrf_gpio_cfg_sense_input(BTN_A_PIN, NRF_GPIO_PIN_PULLUP, NRF_GPIO_PIN_SENSE_LOW);

  sd_power_system_off();  // device resets fully on wake
}

void readButtons() {
  // Button A
  if (digitalRead(BTN_A_PIN) == LOW && !btnA_pressed) {
    btnA_pressed = true;
    lastCommand = 'A';
    lastCommandTime = millis();
    if (radarActive) {
      Serial.println("Button A pressed → Stop Radar");
      triggerVibration('A');
      stopRadar();
    } else {
      Serial.println("Button A pressed → Click + Radar");
      triggerVibration('A');
      startRadar();
    }
  } else if (digitalRead(BTN_A_PIN) == HIGH) {
    btnA_pressed = false;
  }

  // Button B
  if (digitalRead(BTN_B_PIN) == LOW && !btnB_pressed) {
    btnB_pressed = true;
    lastCommand = 'B';
    lastCommandTime = millis();
    if (radarActive) stopRadar();
    if (matchActive) stopMatch();
    Serial.println("Button B pressed → Double Tap");
    triggerVibration('B');
  } else if (digitalRead(BTN_B_PIN) == HIGH) {
    btnB_pressed = false;
  }

  // Button C
  if (digitalRead(BTN_C_PIN) == LOW && !btnC_pressed) {
    btnC_pressed = true;
    lastCommand = 'C';
    lastCommandTime = millis();

    bool wasRadarActive = radarActive;
    if (radarActive) stopRadar();

    if (phoneDistanceMode) {
      Serial.println("Button C pressed → Stop phone distance");
      stopMatch();
    } else if (wasRadarActive) {
      Serial.println("Button C pressed → Auto-match animation");
      if (matchActive) stopMatch();
      startMatch();  // matchAutoAnimate = true, dots drift toward center
    } else {
      Serial.println("Button C pressed → Phone distance mode");
      if (matchActive) stopMatch();
      phoneDistanceMode = true;
      startMatch();
      matchAutoAnimate = false;  // dots wait at edges for RSSI, no auto-drift
      sd_ble_gap_rssi_start(Bluefruit.connHandle(), 0, 0);
    }
  } else if (digitalRead(BTN_C_PIN) == HIGH) {
    btnC_pressed = false;
  }
}

void triggerVibration(char cmd) {
  uint8_t pattern = 0;
  
  switch(cmd) {
    case 'A':
      pattern = PATTERN_A;
      bleuart.print("Vibration A triggered\n");
      break;
    case 'B':
      pattern = PATTERN_B;
      bleuart.print("Vibration B triggered\n");
      break;
    case 'C':
      pattern = PATTERN_C;
      bleuart.print("Vibration C triggered\n");
      break;
  }
  
  if (pattern > 0) {
    drv.setWaveform(0, pattern);
    drv.setWaveform(1, 0);
    drv.go();
  }
}

void startGlow() {
  Serial.println("Starting glow effect...");
  glowing = true;
  glow_start_time = millis();
  triggerVibration('C');  // Also trigger vibration
}

void startRadar() {
  Serial.println("Starting ripple animation...");
  radarActive = true;
  radarStartTime = millis();
  rippleLastFrame = millis();
  for (int i = 0; i < RIPPLE_COUNT; i++) {
    rippleR[i] = (RIPPLE_MAX_R / RIPPLE_COUNT) * i;
  }
}

void stopRadar() {
  radarActive = false;
  display.clearDisplay();
  display.display();
}

void startMatch() {
  matchActive = true;
  matchDistance = 100.0;
  matchMoment = false;
  matchAutoAnimate = true;
  matchAnimLastFrame = millis();
  lastMatchSeen = millis();
  Serial.println("Match mode started — dots auto-animating");
}

void stopMatch() {
  matchActive = false;
  matchMoment = false;
  matchAutoAnimate = false;
  phoneDistanceMode = false;
  display.clearDisplay();
  display.display();
  Serial.println("Match mode stopped");
}

void setMatchDistance(float dist) {
  if (!matchActive) startMatch();
  matchAutoAnimate = false;  // real RSSI takes over, disable auto-animation
  lastMatchSeen = millis();
  matchDistance = constrain(dist, 0.0, 100.0);
  // match moment is checked inside displayMatch() each frame
}

void displayMatch() {
  uint32_t now = millis();

  // Slowly drift dots toward center when started manually
  if (matchAutoAnimate && !matchMoment) {
    float delta = (now - matchAnimLastFrame) * MATCH_DEMO_SPEED;
    matchAnimLastFrame = now;
    matchDistance -= delta;
    if (matchDistance < 0.0) matchDistance = 0.0;
    lastMatchSeen = now;  // keep timeout from firing during auto-animation
  }

  // Trigger match moment when dots meet
  if (!matchMoment && matchDistance <= MATCH_THRESHOLD) {
    matchMoment = true;
    matchMomentTime = now;
    inwardLastFrame = now;
    inwardR[0] = RIPPLE_MAX_R;
    drv.setWaveform(0, 14);  // Short Double Click Strong
    drv.setWaveform(1, 0);
    drv.go();
    Serial.println("MATCH MOMENT");
  }

  display.clearDisplay();

  if (matchMoment) {
    // Inward ripple: rings converge from screen edge toward center
    float delta = (now - inwardLastFrame) * RIPPLE_SPEED;
    inwardLastFrame = now;

    inwardR[0] -= delta;
    if (inwardR[0] < 0) inwardR[0] = RIPPLE_MAX_R;

    int r = (int)inwardR[0];
    if (r <= 1) {
      display.fillCircle(64, 32, 1, SH110X_WHITE);
    } else {
      display.drawCircle(64, 32, r, SH110X_WHITE);
    }
  } else {
    // Two dots: start at very screen edge, meet at center
    // dot radius = 8 → leftX=8 puts left edge at x=0 exactly
    float proximity = 1.0 - (matchDistance / 100.0);
    int leftX  = 12  + (int)(52.0 * proximity);   // 12 → 64
    int rightX = 116 - (int)(52.0 * proximity);   // 116 → 64

    display.fillCircle(leftX,  32, 12, SH110X_WHITE);
    display.fillCircle(rightX, 32, 12, SH110X_WHITE);
  }

  display.display();
}

void displayRadar() {
  uint32_t now = millis();

  float delta = (now - rippleLastFrame) * RIPPLE_SPEED;
  rippleLastFrame = now;

  display.clearDisplay();

  for (int i = 0; i < RIPPLE_COUNT; i++) {
    rippleR[i] += delta;
    if (rippleR[i] > RIPPLE_MAX_R) rippleR[i] = 0;

    int r = (int)rippleR[i];
    if (r <= 1) {
      display.fillCircle(64, 32, 1, SH110X_WHITE);
    } else {
      display.drawCircle(64, 32, r, SH110X_WHITE);
    }
  }

  display.display();
}

void displayGlow() {
  uint32_t elapsed = millis() - glow_start_time;
  
  // Check if glow should end
  if (elapsed > glow_duration) {
    glowing = false;
    display.clearDisplay();
    display.display();
    return;
  }
  
  // Calculate breathing intensity using sine wave (0 to 1)
  float phase = (elapsed / (float)glow_duration) * 2.0 * PI;
  float intensity = (sin(phase) + 1.0) / 2.0;
  
  // Convert intensity to pixel count (0-255)
  uint8_t brightness = (uint8_t)(intensity * 255);
  
  // Create smooth full-screen white glow
  display.clearDisplay();
  
  // Smooth breathing effect - fill from bottom up based on brightness
  int fillHeight = (brightness * 64) / 255;
  if (fillHeight > 0) {
    display.fillRect(0, 64 - fillHeight, 128, fillHeight, SH110X_WHITE);
  }
  
  display.display();
}

void updateDisplay() {
  char label[10];
  snprintf(label, sizeof(label), "%s-%s", LANGUAGE_PREF, LANGUAGE_LEARN);

  // At text size 3: each char is 18×24 px
  const int charW = 18;
  const int charH = 24;
  int textW  = strlen(label) * charW;
  int startX = (128 - textW) / 2;
  int startY = (64  - charH) / 2;

  // Circle around the teaching language (first code)
  int prefW   = strlen(LANGUAGE_PREF) * charW;
  int circleX = startX + prefW / 2;
  int circleY = startY + charH / 2;
  int circleR = prefW / 2 + 7;  // text half-width + padding

  display.clearDisplay();
  display.drawCircle(circleX, circleY, circleR, SH110X_WHITE);
  display.setTextSize(3);
  display.setTextColor(SH110X_WHITE);
  display.setCursor(startX, startY);
  display.print(label);
  display.display();
}

void startAdv(void) {
  // Advertising packet
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addTxPower();
  Bluefruit.Advertising.addService(bleuart);

  // Manufacturer data: OLC identifier (0xFFFF) + language code
  // Other devices read this in their scan callback to confirm a language match
  uint8_t mfr_data[4] = {0xFF, 0xFF, (uint8_t)LANGUAGE_PREF[0], (uint8_t)LANGUAGE_PREF[1]};
  Bluefruit.Advertising.addData(BLE_GAP_AD_TYPE_MANUFACTURER_SPECIFIC_DATA, mfr_data, 4);

  // Scan response: device name (too long to fit in main adv packet)
  Bluefruit.ScanResponse.addName();
  
  /* Start Advertising
   * - Enable auto advertising if disconnected
   * - Interval:  fast mode = 20 ms, slow mode = 152.5 ms
   * - Timeout for fast mode is 30 seconds
   * - After the timeout, advertising switches to slow mode
   */
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(32, 244);    // in unit of 0.625 ms
  Bluefruit.Advertising.setFastTimeout(30);      // seconds
  Bluefruit.Advertising.start(0);                 // 0 = Don't stop advertising after n seconds
  
  Serial.println("Advertising started!");
}
