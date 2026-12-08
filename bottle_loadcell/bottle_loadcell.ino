// Bottle firmware, load-cell version (26 Nov 2026).
// Copy of 17112026_ProMini_AccWeightLoRaRecalibrate_v5 (group repo, branch Bottle) with the RFP-602 thin-film
// pressure sensor replaced by a 3 kg bar load cell (YZC-131A, Bitbyg "Vaegt foeler 3Kg") read through an HX711.
// Only the weighing changed: motion wake-up, thresholds, LoRaWAN and the 4-byte payload are identical.
// Library: "HX711 Arduino Library" by Bogdan Necula (Library Manager).
// Wiring: load cell red E+, black E-, green A+, white A- -> HX711; HX711 VCC 3.3 V, GND, DT -> D5, SCK -> D6.

#include <Wire.h>
#include <LowPower.h>
#include <SoftwareSerial.h>
#include <HX711.h>

// =========================================================================
// PIN DEFINITIONS & HARDWARE SETTINGS
// =========================================================================
const int mpuIntPin = 2;          // MPU-6500 INT pin (ATmega328P INT0)
const int hx711DoutPin = 5;       // HX711 DT (data out)
const int hx711SckPin = 6;        // HX711 SCK (clock, also power-down)
const int loraRxPin = 10;         // Connect to RN2483A TX
const int loraTxPin = 11;         // Connect to RN2483A RX
const int loraResetPin = 9;       // Connect to RN2483A RST
const int ledPin = 13;            // On-board LED: boot progress codes (see DEBUG below)

const uint8_t MPU6500_ADDR = 0x68;
SoftwareSerial loraSerial(loraRxPin, loraTxPin);
HX711 scale;

// =========================================================================
// LOAD CELL CALIBRATION (3 kg bar via HX711, gain 128)
// Set CALIBRATION_MODE to 1, upload, follow the Serial Monitor (115200 baud),
// copy the two printed numbers below, set CALIBRATION_MODE back to 0 and upload again.
// =========================================================================
#define CALIBRATION_MODE 0
#define DEBUG_UPLINK 0  // 1 = status uplink on FPort 3 at boot and after every weighing (testing); 0 for the demo
#define LORA_SLEEP 0    // 0 for the demo (3 Dec): RN2483 stays idle (~2.8 mA more), so no wake-up step before each uplink.
                        // With 1, only 2 of 8 sessions got their uplink after a wake through (3 Dec, 08:04-08:28).
const long LOADCELL_ZERO_OFFSET = 365891;    // raw with the EMPTY BOTTLE (lid on) in the holder, so readings = water only.
                                             // Average of 4 weighings 1 Dec 2026 09:52-09:54: 368043 / 364701 / 365656 / 365165.
                                             // Old zero 252196 = empty holder, no bottle (30 Nov); the bottle is ~174 g on it.
const float LOADCELL_COUNTS_PER_G = 652.15;  // calibrated 30 Nov 2026: glass + water, 496 g on a kitchen scale (~0.91 mV/V)

// =========================================================================
// TTN OTAA CREDENTIALS (Must be MSB format from TTN Console)
// =========================================================================
const char* DEV_EUI = "0004A30B010680BA";                 // 16 hex chars
const char* APP_EUI = "B2D337899DD08D35";                 // 16 hex chars
const char* APP_KEY = "905553992010C7E2BC23D9E5BA90DBEC"; // 32 hex chars

// =========================================================================
// THRESHOLDS & TIMING CONSTANTS
// =========================================================================
const uint8_t WOM_THRESHOLD = 10;            // Wake sensitivity (4mg per LSB)
const float STILLNESS_THRESHOLD_G = 0.05;    // Max accel variance (g) to be considered "on table"
const uint32_t STILLNESS_REQUIRED_MS = 5000; // Bottle must be still for 2s before weighing
const uint32_t MEASURE_DURATION = 10000;     // 10-second weight measurement window
const float NOISE_DEADBAND_G = 5.0;          // Ignore shifts smaller than 5g
const float EMPTY_THRESHOLD_G = 15.0;        // Weights <= 15g are considered ~0.0g (empty)
const float REFILL_THRESHOLD_G = 25.0;       // Weight jump >= 25g triggers auto-recalibration
const float BOTTLE_OUT_G = -100.0;           // Below this the bottle is out of the holder (zero = empty bottle, so the
                                             // empty holder reads about -175 to -200 g): keep the baseline, send no drink

// =========================================================================
// STATE VARIABLES
// =========================================================================
float storedWeight = 0.0;      // Baseline weight (grams)
float totalWaterDrunk = 0.0;   // Cumulative daily intake (mL / grams)
volatile bool motionDetected = false;
bool loraIsAsleep = false;

// ISR triggered when MPU-6500 INT pin goes LOW
void wakeUp() {
  motionDetected = true;
  detachInterrupt(digitalPinToInterrupt(mpuIntPin));
}

// =========================================================================
// DEBUG: on-board LED codes, readable on battery without a laptop
//   1 blink  = joining TTN        2 blinks = checking the MPU
//   3 blinks = weighing (5 s)     4 blinks = sending the first uplink
//   one long flash = uplink sent  fast flicker = the step just before failed
// =========================================================================
void blinkCode(uint8_t n) {
  for (uint8_t i = 0; i < n; i++) {
    digitalWrite(ledPin, HIGH); delay(200);
    digitalWrite(ledPin, LOW);  delay(300);
  }
  delay(700);
}

void flickerError() {
  for (uint8_t i = 0; i < 15; i++) {
    digitalWrite(ledPin, HIGH); delay(40);
    digitalWrite(ledPin, LOW);  delay(40);
  }
  delay(700);
}

void longFlash() {
  digitalWrite(ledPin, HIGH); delay(1000);
  digitalWrite(ledPin, LOW);
}

// =========================================================================
// I2C HELPER FUNCTIONS (MPU-6500)
// =========================================================================
// Reads WHO_AM_I (0x75) and prints the I2C result. true = the MPU answers.
bool mpuOk = false;        // last checkMPU() result (debug uplink)
uint8_t lastMpuErr = 0xFF; // its I2C result: 0 OK, 2 no answer, 5 bus stuck, FF = not checked

bool checkMPU() {
  Wire.beginTransmission(MPU6500_ADDR);
  Wire.write(0x75);
  uint8_t err = Wire.endTransmission(false);
  uint8_t n = Wire.requestFrom(MPU6500_ADDR, (uint8_t)1);
  uint8_t id = n ? Wire.read() : 0;
  Serial.print(F("[MPU] I2C result ")); Serial.print(err);
  Serial.print(F(" (0 = OK, 2 = no answer, 5 = bus stuck), WHO_AM_I = 0x")); Serial.print(id, HEX);
  Serial.println(F(" (0x70 = MPU-6500, 0x71 = MPU-9250)"));
  lastMpuErr = err;
  mpuOk = (err == 0 && n == 1);
  return mpuOk;
}

void writeRegister(uint8_t reg, uint8_t data) {
  Wire.beginTransmission(MPU6500_ADDR);
  Wire.write(reg);
  Wire.write(data);
  Wire.endTransmission();
}

uint8_t clearMPUInterruptStatus() {
  Wire.beginTransmission(MPU6500_ADDR);
  Wire.write(0x3A);
  Wire.endTransmission(false);
  Wire.requestFrom(MPU6500_ADDR, (uint8_t)1);
  return Wire.available() ? Wire.read() : 0;
}

void configureMPU6500_WOM() {
  writeRegister(0x6B, 0x80); // Reset
  delay(100);
  writeRegister(0x6B, 0x00); // Wake up
  delay(10);
  writeRegister(0x6C, 0x07); // Disable gyro, enable accel
  writeRegister(0x19, 0x00); // Sample rate divider
  writeRegister(0x1C, 0x00); // +-2g range (16384 LSB/g)
  writeRegister(0x1D, 0x09); // Low-power DLPF
  writeRegister(0x69, 0xC0); // Enable Wake-on-Motion logic
  writeRegister(0x1F, WOM_THRESHOLD);
  writeRegister(0x37, 0xB0); // Active LOW, latched interrupt
  writeRegister(0x38, 0x40); // Enable WOM interrupt
  writeRegister(0x6B, 0x20); // Enter low-power duty-cycle mode
}

// Reads raw accelerometer magnitude in g's to check if bottle is stationary
float getAccelMagnitude() {
  Wire.beginTransmission(MPU6500_ADDR);
  Wire.write(0x3B); // ACCEL_XOUT_H
  Wire.endTransmission(false);
  Wire.requestFrom(MPU6500_ADDR, (uint8_t)6);

  if (Wire.available() == 6) {
    int16_t ax = (Wire.read() << 8) | Wire.read();
    int16_t ay = (Wire.read() << 8) | Wire.read();
    int16_t az = (Wire.read() << 8) | Wire.read();

    float gx = ax / 16384.0;
    float gy = ay / 16384.0;
    float gz = az / 16384.0;

    return sqrt(gx * gx + gy * gy + gz * gz);
  }
  return 1.0;
}

// Blocks until the bottle has been completely still for STILLNESS_REQUIRED_MS
void waitUntilBottleIsStill() {
  Serial.println(F("[MOTION] Waiting for bottle to be placed down and become still..."));
  
  // Temporarily wake MPU from duty-cycle mode for continuous accel polling
  writeRegister(0x6B, 0x00); 
  delay(20);

  uint32_t stillStartTime = 0;
  float lastMag = getAccelMagnitude();

  while (true) {
    delay(100);
    float currentMag = getAccelMagnitude();
    float delta = abs(currentMag - lastMag);
    lastMag = currentMag;

    // Check if acceleration change is tiny AND total magnitude is close to 1g (resting flat)
    if (delta < STILLNESS_THRESHOLD_G && abs(currentMag - 1.0) < 0.15) {
      if (stillStartTime == 0) {
        stillStartTime = millis();
      } else if (millis() - stillStartTime >= STILLNESS_REQUIRED_MS) {
        Serial.println(F("[MOTION] Bottle is stationary on table."));
        break;
      }
    } else {
      stillStartTime = 0; // Reset timer if movement resumes
    }
  }

  // Put MPU back into low-power WOM duty-cycle mode
  writeRegister(0x6B, 0x20);
}

// =========================================================================
// WEIGHT MEASUREMENT HELPER
// =========================================================================
bool lastWeighOk = false; // false = the HX711 gave no reading in the last measureAverageWeight()
uint8_t lastSamples = 0;  // readings in the last measureAverageWeight() (debug uplink)
long lastRawAvg = 0;      // their average raw value; with the empty holder in = the zero offset

float measureAverageWeight(uint32_t durationMs) {
  scale.power_up();
  delay(400);   // HX711 output settles ~400 ms after power-up (10 samples/s mode)
  if (scale.wait_ready_timeout(1000)) scale.read(); // discard the first conversion; read() alone waits forever on a loose lead

  uint32_t startTime = millis();
  float sum = 0.0;
  int count = 0;

  while (millis() - startTime < durationMs) {
    if (scale.wait_ready_timeout(200)) {
      sum += scale.get_units(1); // grams: (raw - LOADCELL_ZERO_OFFSET) / LOADCELL_COUNTS_PER_G
      count++;
    }
    delay(150); // with the ~100 ms conversion: about 4 samples per second, as before
  }
  scale.power_down(); // ~1.5 mA when on, < 1 uA powered down

  lastWeighOk = (count > 0);
  lastSamples = (count > 255) ? 255 : count;
  if (!lastWeighOk) {
    lastRawAvg = 0;
    Serial.println(F("[HX711] Not answering - check DT -> D5, SCK -> D6, VCC, GND"));
    return 0.0;
  }
  float grams = sum / count;
  lastRawAvg = (long)(grams * LOADCELL_COUNTS_PER_G) + LOADCELL_ZERO_OFFSET;
  Serial.print(F("[HX711] ")); Serial.print(count);
  Serial.print(F(" samples, avg raw ")); Serial.print(lastRawAvg);
  Serial.print(F(" = ")); Serial.print(grams, 1); Serial.println(F(" g"));
  return grams;
}

#if CALIBRATION_MODE
// Prints LOADCELL_ZERO_OFFSET and LOADCELL_COUNTS_PER_G, then shows live grams. Never returns.
void runCalibration() {
  scale.power_up();
  Serial.println(F("[CAL] Remove the bottle from the platform. Measuring zero in 5 s..."));
  delay(5000);
  long zero = scale.read_average(20);
  Serial.print(F("[CAL] LOADCELL_ZERO_OFFSET = "));
  Serial.println(zero);

  Serial.println(F("[CAL] Put a known weight on the platform (e.g. the bottle, weighed on a kitchen scale),"));
  Serial.println(F("[CAL] then type its mass in grams and press Enter:"));
  while (!Serial.available()) {}
  float known = Serial.parseFloat();
  long loaded = scale.read_average(20);
  float countsPerGram = (loaded - zero) / known;
  Serial.print(F("[CAL] LOADCELL_COUNTS_PER_G = "));
  Serial.println(countsPerGram, 2);
  Serial.println(F("[CAL] Copy both values into the sketch, set CALIBRATION_MODE to 0 and upload again."));

  while (true) {
    Serial.print(F("  live: "));
    Serial.print((scale.read_average(5) - zero) / countsPerGram, 1);
    Serial.println(F(" g"));
    delay(500);
  }
}
#endif

// =========================================================================
// RN2483A LORAWAN HELPER FUNCTIONS
// =========================================================================

String readLoRaLine(uint32_t timeout = 2000) {
  loraSerial.listen();
  uint32_t start = millis();
  String line = "";
  while (millis() - start < timeout) {
    while (loraSerial.available()) {
      char c = loraSerial.read();
      if (c == '\n') {
        line.trim();
        if (line.length() > 0) return line;
      } else if (c != '\r') {
        line += c;
      }
    }
  }
  line.trim();
  return line;
}

// Forces RN2483A to switch to or wake at 9600 baud and clears its UART parser
void autobaud9600() {
  loraSerial.end();
  pinMode(loraTxPin, OUTPUT);
  digitalWrite(loraTxPin, LOW); // Send UART Break condition (min ~2ms at 9600)
  delay(25);
  digitalWrite(loraTxPin, HIGH);
  delay(10);

  loraSerial.begin(9600);
  loraSerial.listen();
  loraSerial.write(0x55);       // Autobaud synchronization character
  delay(50);
  loraSerial.print("\r\n");     // Terminate line so RN2483A command buffer is clean
  delay(150);
  while (loraSerial.available()) loraSerial.read(); // Flush "ok" or "invalid_param"
}

String sendLoRaCmd(String cmd, uint32_t timeout = 2000) {
  loraSerial.listen();
  while (loraSerial.available()) loraSerial.read(); // Flush RX buffer
  Serial.print(F("  >> CMD: "));
  Serial.println(cmd);

  loraSerial.print(cmd);
  loraSerial.print("\r\n"); // RN2483A strictly requires explicit \r\n

  String resp = readLoRaLine(timeout);
  Serial.print(F("  << RSP: "));
  Serial.println(resp);
  return resp;
}

// Wakes RN2483A from sys sleep and verifies it responds to commands
void wakeLoRa() {
  Serial.println(F("[LORA] Waking RN2483A from sleep..."));

  for (int attempt = 1; attempt <= 3; attempt++) {
    autobaud9600();
    
    // Test if the RN2483A UART is awake and synced
    String ver = sendLoRaCmd("sys get ver", 1000);
    if (ver.startsWith("RN2483")) {
      loraIsAsleep = false;
      return;
    }
    Serial.println(F("  [!] Wake attempt failed, retrying..."));
    delay(200);
  }
}

bool initLoRaWAN() {
  Serial.println(F("[LORA] Hard resetting RN2483A..."));
  pinMode(loraResetPin, OUTPUT);
  digitalWrite(loraResetPin, LOW);
  delay(200);
  digitalWrite(loraResetPin, HIGH);
  delay(1000); // Wait for RN2483A to finish booting

  // Downshift RN2483A baud rate to 9600 so SoftwareSerial doesn't corrupt data
  autobaud9600();
  loraIsAsleep = false;

  // Verify communication and reset MAC layer (EU868)
  sendLoRaCmd("sys get ver");
  sendLoRaCmd("mac reset 868");

  // Configure TTN v3 parameters
  sendLoRaCmd(String("mac set deveui ") + DEV_EUI);
  sendLoRaCmd(String("mac set appeui ") + APP_EUI);
  sendLoRaCmd(String("mac set appkey ") + APP_KEY);
  sendLoRaCmd("mac set rx2 3 869525000"); // Required for TTN EU868 RX2 window (SF9)
  sendLoRaCmd("mac set dr 5");            // Start at SF7 for reliable initial join
  sendLoRaCmd("mac set adr on");
  sendLoRaCmd("mac save", 5000);          // Saving to EEPROM takes ~1-2 seconds

  Serial.println(F("[LORA] Joining TTN via OTAA..."));
  String joinCmdResp = sendLoRaCmd("mac join otaa", 2000);

  if (joinCmdResp == "ok") {
    // Wait up to 15 seconds for the second asynchronous line ("accepted" or "denied")
    String netStatus = readLoRaLine(15000);
    Serial.println("  Network status: " + netStatus);
    if (netStatus == "accepted") {
      Serial.println(F("[LORA] Successfully connected to TTN!"));
      return true;
    }
  }
  Serial.println(F("[LORA] Warning: OTAA join failed or timed out. Check keys/gateway."));
  return false;
}

void loraTx(uint8_t port, const char* hexPayload); // below

void sendLoRaHexPayload(float drunkDelta, float currentBottleWeight) {
  // Convert floats to 16-bit unsigned integers (grams/mL)
  uint16_t deltaInt = (drunkDelta > 0) ? (uint16_t)round(drunkDelta) : 0;
  uint16_t weightInt = (currentBottleWeight > 0) ? (uint16_t)round(currentBottleWeight) : 0;

  // Format into a 4-byte (8-character) Hex string
  char hexPayload[9];
  sprintf(hexPayload, "%04X%04X", deltaInt, weightInt);
  loraTx(1, hexPayload);
}

// Supply voltage in mV, measured against the internal 1.1 V reference (about +-10 %).
// Stays ~3300 while the regulator has headroom; drops when the 18650 runs down.
uint16_t readVccMv() {
  ADCSRA |= _BV(ADEN);                                    // ADC on (sleep may have switched it off)
  ADMUX = _BV(REFS0) | _BV(MUX3) | _BV(MUX2) | _BV(MUX1); // reference AVcc, input = 1.1 V bandgap
  delay(2);
  ADCSRA |= _BV(ADSC);
  uint32_t t0 = millis();
  while (bit_is_set(ADCSRA, ADSC)) { if (millis() - t0 > 10) return 0; }
  uint16_t adc = ADC;
  return adc ? (uint16_t)(1125300UL / adc) : 0;
}

// Debug status uplink on FPort 3 (14 bytes), decoded by project/ttn/bottle-uplink-formatter.js.
// Supabase stores it in uplinks but ignores it: drinks are read from FPort 1 only (FPort 2 = character poll).
//   event: 0 boot, 1 refill from empty, 2 refill, 3 drank, 4 no change, 5 load cell failed, 6 bottle out
void sendDebugUplink(uint8_t event, float weight, float baseline) {
#if DEBUG_UPLINK
  int16_t w = (int16_t)constrain(lround(weight), -32000L, 32000L);   // signed: negative weights stay visible
  int16_t b = (int16_t)constrain(lround(baseline), -32000L, 32000L);
  uint8_t flags = (mpuOk ? 1 : 0) | (lastWeighOk ? 2 : 0);
  char hex[29];
  sprintf(hex, "%02X%02X%02X%02X%08lX%04X%04X%04X", event, flags, lastMpuErr, lastSamples,
          (unsigned long)lastRawAvg, (uint16_t)w, (uint16_t)b, readVccMv());
  loraTx(3, hex);
#endif
}

void loraTx(uint8_t port, const char* hexPayload) {
  // Wake the RN2483A properly if it was put to sleep
  if (loraIsAsleep) {
    wakeLoRa();
  }

  Serial.print(F("[LORA] Sending Hex Payload (Port "));
  Serial.print(port);
  Serial.print(F("): "));
  Serial.println(hexPayload);

  // Attempt transmission (with retry in case EU868 duty cycle returns "no_free_ch")
  bool sent = false;
  for (int attempt = 1; attempt <= 5; attempt++) {
    String resp = sendLoRaCmd("mac tx uncnf " + String(port) + " " + String(hexPayload), 2000);

    if (resp == "ok") {
      // Wait up to 20s for "mac_tx_ok" or downlink after TTN's 5s/6s RX1/RX2 windows close!
      String txStatus = readLoRaLine(20000);
      Serial.println("  TX Status: " + txStatus);
      sent = (txStatus == "mac_tx_ok" || txStatus.startsWith("mac_rx"));
      break;
    }
    else if (resp == "not_joined") {
      Serial.println(F("  [!] Not joined: the join at boot failed. Restart the board to join again."));
      break;
    }
    else if (resp == "no_free_ch" || resp == "busy") {
      Serial.print(F("  [!] Radio returned "));
      Serial.print(resp);
      Serial.println(F(". Waiting 10s before retry..."));
      delay(10000);
    } 
    else {
      Serial.println(F("  [!] Unexpected MAC response. Re-syncing UART and retrying..."));
      autobaud9600();
    }
  }
  if (sent) longFlash(); else flickerError();
}

void sleepLoRa() {
#if !LORA_SLEEP
  return; // radio stays idle; loraIsAsleep stays false, so loraTx() never needs wakeLoRa()
#endif
  // Already asleep (nothing was sent this wake-up): send nothing. Text on its UART can wake a sleeping RN2483,
  // and the sleep command itself is then lost, so it stayed idle at ~2.8 mA (measured 4.4 vs 1.6 mA, 1 Dec 2026).
  if (loraIsAsleep) return;
  Serial.println(F("[LORA] Putting RN2483A to sleep..."));
  
  delay(200);
  while (loraSerial.available()) loraSerial.read();

  loraSerial.print("sys sleep 86400000\r\n");
  
  String immediateResp = readLoRaLine(500);
  if (immediateResp == "busy") {
    Serial.println(F("  [!] Radio still busy with RX windows, waiting 5s before sleeping..."));
    delay(5000);
    while (loraSerial.available()) loraSerial.read();
    loraSerial.print("sys sleep 86400000\r\n");
    delay(200);
  }

  loraIsAsleep = true;
}

// =========================================================================
// SETUP (STEP 1 & STEP 2)
// =========================================================================
void setup() {
  Serial.begin(115200);
  pinMode(mpuIntPin, INPUT_PULLUP);

  pinMode(ledPin, OUTPUT);

  Wire.begin();
  Wire.setClock(400000);
  Wire.setWireTimeout(25000, true); // a stuck I2C lead gives error 5 instead of freezing the board
  delay(1000); // gap after the bootloader's own LED flash, so the codes below are easy to count

  Serial.println(F("\n=========================================="));
  Serial.println(F("   SMART WATER BOTTLE SYSTEM STARTING     "));
  Serial.println(F("=========================================="));

  // 1. Load cell (HX711)
  scale.begin(hx711DoutPin, hx711SckPin);
#if CALIBRATION_MODE
  runCalibration(); // never returns
#endif
  scale.set_offset(LOADCELL_ZERO_OFFSET);
  scale.set_scale(LOADCELL_COUNTS_PER_G);
  scale.power_down();

  // 1a. Initialize LoRaWAN connection
  blinkCode(1);
  if (!initLoRaWAN()) flickerError();

  // 1b. Configure Accelerometer Wake-on-Motion
  blinkCode(2);
  Serial.println(F("[INIT] Configuring MPU-6500 Wake-on-Motion..."));
  if (!checkMPU()) flickerError();
  configureMPU6500_WOM();
  clearMPUInterruptStatus();

  // 1c. Establish starting weight over 5 seconds
  blinkCode(3);
  Serial.println(F("[INIT] Measuring starting baseline weight over 5 seconds..."));
  storedWeight = measureAverageWeight(5000);
  if (!lastWeighOk) flickerError();

  // 2. Store starting weight & report
  Serial.println(F("------------------------------------------"));
  Serial.print(F("[INIT COMPLETE] Stored Baseline Weight: "));
  Serial.print(storedWeight, 1);
  Serial.println(F(" g"));
  Serial.println(F("==========================================\n"));

  // Send initial baseline weight (0g drunk, current bottle weight); skipped if the load cell gave nothing,
  // so a dead sensor is not reported as an empty bottle
  blinkCode(4);
  if (lastWeighOk) {
    sendLoRaHexPayload(0, storedWeight);
  } else {
    Serial.println(F("[INIT] No first data uplink: the load cell did not answer."));
  }
  sendDebugUplink(0, storedWeight, storedWeight); // FPort 3: boot status, sent even if a sensor failed
}

// =========================================================================
// MAIN LOOP (STEPS 3 THROUGH 8)
// =========================================================================
void loop() {
  // 3. Go to sleep (both LoRa radio and Pro Mini)
  sleepLoRa();
  clearMPUInterruptStatus();
  motionDetected = false;
  attachInterrupt(digitalPinToInterrupt(mpuIntPin), wakeUp, LOW);

  Serial.println(F("[SLEEP] Radio & MCU entering deep sleep..."));
  Serial.flush();

  LowPower.powerDown(SLEEP_FOREVER, ADC_OFF, BOD_OFF);

  // =========================================================================
  // 4. WAKE UP FROM MOVEMENT DETECTED BY ACCELEROMETER
  // =========================================================================
  delay(50);
  uint8_t intStatus = clearMPUInterruptStatus();

  if (motionDetected || (intStatus & 0x40)) {
    Serial.println(F("\n=========================================="));
    Serial.println(F("[WAKE] Bottle moved!"));

    // 5. Check if bottle is still moving; wait until it rests on table again
    waitUntilBottleIsStill();

    // 6. Measure new weight over 10 seconds and subtract from baseline
    Serial.println(F("[MEASURE] Weighing bottle for 10 seconds..."));
    float newWeight = measureAverageWeight(MEASURE_DURATION);
    if (!lastWeighOk) {
      Serial.println(F("[MEASURE] Skipped: the load cell did not answer (no false drink sent)."));
      sendDebugUplink(5, 0, storedWeight);
      return; // back to sleep on the next loop()
    }
    if (newWeight < BOTTLE_OUT_G) {
      // Bottle taken out: not a drink. Keep the old baseline, so putting it back compares with the weight before it left.
      Serial.print(F("[MEASURE] Bottle out of the holder (")); Serial.print(newWeight, 1);
      Serial.println(F(" g): baseline kept, nothing sent on FPort 1."));
      sendDebugUplink(6, newWeight, storedWeight);
      return;
    }
    float prevBaseline = storedWeight;
    uint8_t debugEvent = 4; // 4 = no change, unless a case below sets otherwise
    float weightChange = newWeight - storedWeight; // Positive = weight added, Negative = water drunk

    Serial.println(F("------------------------------------------"));
    Serial.print(F("  Previous Baseline : ")); Serial.print(storedWeight, 1); Serial.println(F(" g"));
    Serial.print(F("  New Measured Wt   : ")); Serial.print(newWeight, 1); Serial.println(F(" g"));
    Serial.print(F("  Net Weight Change : ")); Serial.print(weightChange, 1); Serial.println(F(" g"));

    // 7. Evaluate state: Empty (~0g), Refill Spike, or Water Drunk
    // CASE A: Baseline was ~0.0g (empty) and a large weight spike is detected -> Auto-Recalibrate!
    if (storedWeight <= EMPTY_THRESHOLD_G && newWeight >= REFILL_THRESHOLD_G) {
      storedWeight = newWeight;
      Serial.print(F("  >> [REFILL / RECALIBRATED] Spike from ~0g detected! New Baseline: "));
      Serial.print(storedWeight, 1);
      Serial.println(F(" g"));
      sendLoRaHexPayload(0, storedWeight);
      debugEvent = 1;
    }
    // CASE B: Bottle was not empty, but weight increased significantly -> Refilled / Topped up!
    else if (weightChange >= REFILL_THRESHOLD_G) {
      storedWeight = newWeight;
      Serial.print(F("  >> [REFILLED] Bottle topped up (+"));
      Serial.print(weightChange, 1);
      Serial.print(F(" g). New Baseline: "));
      Serial.print(storedWeight, 1);
      Serial.println(F(" g"));
      sendLoRaHexPayload(0, storedWeight);
      debugEvent = 2;
    }
    // CASE C: Weight decreased beyond the deadband -> Water Drunk (including down to 0g)
    else if (weightChange < -NOISE_DEADBAND_G) {
      float drunkAmount = storedWeight - newWeight;
      totalWaterDrunk += drunkAmount;
      storedWeight = newWeight; // If newWeight is ~0.0g, next refill spike triggers CASE A!

      Serial.print(F("  >> [DRANK] "));
      Serial.print(drunkAmount, 1);
      Serial.println(F(" mL"));
      if (storedWeight <= EMPTY_THRESHOLD_G) {
        Serial.println(F("  >> [INFO] Bottle is now at ~0.0g (empty). Next weight spike will auto-recalibrate."));
      }
      sendLoRaHexPayload(drunkAmount, storedWeight);
      debugEvent = 3;
    }
    // CASE D: Minor shift within noise deadband
    else {
      Serial.println(F("  >> [NO CHANGE] Movement within noise deadband."));
    }
    sendDebugUplink(debugEvent, newWeight, prevBaseline); // FPort 3: what was measured and decided

    Serial.print(F("  TOTAL DRUNK TODAY : ")); Serial.print(totalWaterDrunk, 1); Serial.println(F(" mL"));
    Serial.println(F("==========================================\n"));
  }
  // 8. Loop repeats -> goes right back to sleep
}