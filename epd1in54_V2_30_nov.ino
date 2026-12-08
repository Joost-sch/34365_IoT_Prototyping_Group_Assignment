/* Connect the e-paper as follows:
 * e-paper -- Arduino
 * Busy -- 7
 * RST -- 8
 * DC -- 9
 * CS -- 10
 * CLK -- 13
 * DIN -- 11
 * Vcc -- VCC
 * Gnd -- Gnd
 *
 * Connect the RN2xx3 as follows:
 * RN2xx3 -- Arduino
 * Uart TX -- 6   (= Arduino RX)
 * Uart RX -- 5   (= Arduino TX)
 * Reset -- 4
 * Vcc -- Vcc
 * Gnd -- Gnd
 *
 * Behaviour:
 *  - joins TTN (OTAA) in setup()
 *  - sends one uplink every UPLINK_INTERVAL_MS (Class A: downlink can only
 *    arrive in the RX windows right after an uplink)
 *  - a downlink of 0/1/2 (raw byte 0x00-0x02, or ASCII '0'-'2') selects the face
 *  - the display is only refreshed when the state changes
 *  - type 0, 1 , 2 , 3 in the Serial Monitor (9600 baud) to test the display
 */

#define TX_PIN 6   // RN2xx3 TX -> Arduino pin 6 (Arduino RX)
#define RX_PIN 5   // RN2xx3 RX <- Arduino pin 5 (Arduino TX)
#define reset_PIN 4

#define X_POS 48
#define Y_POS 52
#define IMAGE_WIDTH 96
#define IMAGE_HEIGHT 96

// Dewdrop bitmap: 104 x 137 px (drop scaled x2.4, about 2/3 of screen height), centred on the 200x200 display
#define DROP_W 104   // 13 bytes per row (multiple of 8)
#define DROP_H 137
#define DROP_X 48    // multiple of 8 (48 + 104 + 48 = 200, centred)
#define DROP_Y 31

#define UPLINK_INTERVAL_MS 30000UL   // 30 s for the 3 Dec demo; the product polls every 20 min (1200000UL)
#define START_STATE 0               // face shown at power-up (0 sad, 1 neutral, 2 happy, 3 excited)

#include <SPI.h>
#include "epd1in54_V2.h"
#include "imagedata.h"
#include "dewdrop.h"
#include <stdio.h>
#include <rn2xx3.h>
#include <SoftwareSerial.h>
#include <avr/sleep.h>
#include <avr/wdt.h>

// Set to 0 when you no longer need the free-RAM printout (AVR only)
#define DEBUG_FREE_RAM 0
#define USE_POWERDOWN 1 // 1 = ATmega i power-down mellem uplinks (kun aktiv naar USE_LORAWAN 1). 0 = altid vaagen (Serial-test virker hele tiden)
#define USE_LORAWAN 1   // 0 = LoRaWAN slaaet fra (kun display + Serial-test), 1 = brug LoRaWAN/TTN

#if DEBUG_FREE_RAM
int freeRam()
{
  extern int __heap_start, *__brkval;
  int v;
  return (int)&v - (__brkval == 0 ? (int)&__heap_start : (int)__brkval);
}
#endif

Epd epd;

// SoftwareSerial(rxPin, txPin): Arduino RX = pin 6, TX = pin 5
SoftwareSerial mySerial(TX_PIN, RX_PIN);
rn2xx3 myLora(mySerial);

int currentState = -1;            // -1 = nothing shown yet
unsigned long lastUplink = 0;
unsigned long lastJoinTry = 0;
bool radioJoined = false;

// ---------- Power-down (ATmega) ----------
// millis() stands still while the ATmega is in power-down. All timing therefore uses
// nowMs() = millis() + the time we have been asleep (estimated from the watchdog ticks).
unsigned long sleptMs = 0;
unsigned long nowMs() { return millis() + sleptMs; }

#if USE_POWERDOWN && USE_LORAWAN
volatile bool wdtFired = false;
ISR(WDT_vect) { wdtFired = true; }   // the watchdog interrupt only wakes the CPU

// Sleep ~8 s (wdtBits = WDP3|WDP0) or ~1 s (WDP2|WDP1) in power-down.
// Watchdog in INTERRUPT mode only (no reset). Loops until the watchdog itself woke us
// (another interrupt, e.g. a pin change from SoftwareSerial, must not shorten the sleep).
void sleepOnce(uint8_t wdtBits)
{
  wdtFired = false;
  uint8_t adcsra = ADCSRA;
  ADCSRA &= ~(1 << ADEN);                         // ADC off while sleeping
  MCUSR &= ~(1 << WDRF);
  noInterrupts();
  wdt_reset();
  WDTCSR |= (1 << WDCE) | (1 << WDE);
  WDTCSR = (1 << WDIE) | wdtBits;
  interrupts();
  set_sleep_mode(SLEEP_MODE_PWR_DOWN);
  while (true)
  {
    noInterrupts();
    if (wdtFired) { interrupts(); break; }        // woken by the watchdog: done
    sleep_enable();
    sleep_bod_disable();                          // brown-out detector off while asleep
    interrupts();                                 // the instruction after this still runs before any ISR
    sleep_cpu();
    sleep_disable();
  }
  wdt_disable();
  ADCSRA = adcsra;
}

// Sleep until the next job is due (remainingMs from now). 8 s steps first, then 1 s steps.
void powerDownFor(unsigned long remainingMs)
{
  if (remainingMs < 1000UL) return;
  Serial.print(F("Power-down ~"));
  Serial.print(remainingMs / 1000UL);
  Serial.println(F(" s"));
  Serial.flush();                                 // let the UART finish before the clocks stop

  while (remainingMs >= 8000UL)
  {
    sleepOnce((1 << WDP3) | (1 << WDP0));         // 8 s
    sleptMs += 8000UL;
    remainingMs -= 8000UL;
  }
  while (remainingMs >= 1000UL)
  {
    sleepOnce((1 << WDP2) | (1 << WDP1));         // 1 s
    sleptMs += 1000UL;
    remainingMs -= 1000UL;
  }
}
#endif

// ---------- Display ----------

void showState(int state)
{
  const unsigned char *img = nullptr;
  switch (state)
  {
    case 0: img = dewdropSad;     Serial.println(F("Displaying SAD"));     break;
    case 1: img = dewdropNeutral; Serial.println(F("Displaying NEUTRAL")); break;
    case 2: img = dewdropHappy;   Serial.println(F("Displaying HAPPY"));   break;
    case 3: img = dewdropExcited; Serial.println(F("Displaying EXCITED")); break;
    default:
      Serial.println(F("Invalid state"));
      return;
  }

  epd.LDirInit();
  epd.DisplayImageFullFrame(img, DROP_X, DROP_Y, DROP_W, DROP_H);
  epd.Sleep();
  currentState = state;
}

// ---------- LoRaWAN ----------

// Bounded check that the RN2483 answers (the library's autobaud() would wait forever).
bool radioAnswers()
{
  mySerial.setTimeout(1500);
  for (byte i = 0; i < 3; i++)
  {
    while (mySerial.available()) mySerial.read();
    pinMode(RX_PIN, OUTPUT);                 // Arduino TX pin: send break, then 0x55 for autobaud
    digitalWrite(RX_PIN, LOW);  delay(5);
    digitalWrite(RX_PIN, HIGH); delay(5);
    mySerial.write((uint8_t)0x55);
    delay(100);
    mySerial.print(F("sys get ver\r\n"));
    String r = mySerial.readStringUntil('\n');
    if (r.length() > 3) return true;
  }
  return false;
}

// Returns true if the radio answered AND joined TTN. Never blocks forever.
bool initialize_radio()
{
  pinMode(reset_PIN, OUTPUT);
  digitalWrite(reset_PIN, LOW);
  delay(500);
  digitalWrite(reset_PIN, HIGH);
  delay(1000);
  mySerial.flush();

  if (!radioAnswers())
  {
    Serial.println(F("RN2483 not answering. Check wiring/power."));
    return false;
  }

  myLora.autobaud();

  String hweui = myLora.hweui();
  if (hweui.length() != 16)
  {
    Serial.println(F("Could not read DevEUI from RN2483."));
    return false;
  }
  Serial.print(F("DevEUI (hweui): "));
  Serial.println(hweui);

  Serial.println(F("Trying to join TTN"));

  const char *appEui = "B2D337899DD08D35";
  const char *appKey = "D56AE2F720709BC53FC5F8CF6E7178FE";

  bool join_result = myLora.initOTAA(appEui, appKey);
  if (!join_result)
  {
    Serial.println(F("Unable to join. No gateway coverage, wrong keys or wrong frequency plan? Will retry later."));
    return false;
  }

  Serial.println(F("Successfully joined TTN"));
  return true;
}

// PLACEHOLDER: replace with your real measurement (e.g. water level 0-100 %)
byte readSensorPercent()
{
  return 0;
}

// Parse downlink payload (hex string from rn2xx3) to state 0/1/2.
// Accepts raw byte (0x00/0x01/0x02) and ASCII ('0'/'1'/'2' = 0x30/0x31/0x32).
int parseDownlink(String hex)
{
  hex.trim();
  if (hex.length() < 2) return -1;

  long value = strtol(hex.substring(0, 2).c_str(), NULL, 16);
  if (value >= 0 && value <= 3) return (int)value;
  if (value >= '0' && value <= '3') return (int)(value - '0');
  return -1;
}

uint8_t txFails = 0;   // uplinks failed in a row; 3 -> join TTN again

void sendUplinkAndCheckDownlink()
{
  // FPort 2 + the face shown now (00-03). The backend stores it in character_logs and runs the
  // 20-minute step-down on every companion uplink. (txBytes() always sends on FPort 1.)
  char hex[3];
  sprintf(hex, "%02X", currentState < 0 ? 0 : currentState);
  Serial.print(F("Sending uplink on FPort 2: "));
  Serial.println(hex);
  TX_RETURN_TYPE result = myLora.txCommand("mac tx uncnf 2 ", hex, false);

  switch (result)
  {
    case TX_FAIL:
      Serial.println(F("Uplink failed"));
      if (++txFails >= 3)
      {
        Serial.println(F("3 failed uplinks in a row: joining TTN again"));
        radioJoined = false;   // loop() retries initialize_radio() every UPLINK_INTERVAL_MS
        txFails = 0;
      }
      break;

    case TX_SUCCESS:
      txFails = 0;
      Serial.println(F("Uplink sent, no downlink"));
      break;

    case TX_WITH_RX:
    {
      txFails = 0;
      String rx = myLora.getRx();
      myLora.sendRawCommand(F("mac set adr off")); // the RN2483 turns ADR back on after a downlink; TTN's ADR request then breaks the next uplink (seen 12 + 19 Nov)
      Serial.print(F("Downlink: "));
      Serial.println(rx);

      int newState = parseDownlink(rx);
      if (newState != -1 && newState != currentState)
      {
        showState(newState);
      }
      break;
    }
  }

}


void setup()
{
  Serial.begin(9600);
  mySerial.begin(9600);
  Serial.println(F("Startup"));

  showState(START_STATE);   // show a face right away so the display is visibly working

#if USE_LORAWAN
  radioJoined = initialize_radio();
  lastJoinTry = nowMs();
#endif

#if DEBUG_FREE_RAM
  Serial.print(F("Free RAM: "));
  Serial.println(freeRam());
#endif

#if USE_LORAWAN
  if (radioJoined)
  {
    sendUplinkAndCheckDownlink();
    lastUplink = nowMs();
  }
#endif
}

void loop()
{
  // Optional manual test via Serial Monitor: type 0, 1 or 2
  // Only the characters '0', '1' and '2' select a face; everything else (newline, noise) is ignored.
  // (Serial.parseInt() returns 0 for non-numbers, which used to show SAD for any stray byte.)
  while (Serial.available() > 0)
  {
    int c = Serial.read();
    if (c >= '0' && c <= '3')
    {
      showState(c - '0');
    }
  }

#if USE_LORAWAN
  if (!radioJoined)
  {
    // Not joined yet (e.g. no gateway): try again every UPLINK_INTERVAL_MS. The display and Serial test keep working.
    if (nowMs() - lastJoinTry >= UPLINK_INTERVAL_MS)
    {
      lastJoinTry = nowMs();
      radioJoined = initialize_radio();
      if (radioJoined)
      {
        sendUplinkAndCheckDownlink();
        lastUplink = nowMs();
      }
    }
  }
  else if (nowMs() - lastUplink >= UPLINK_INTERVAL_MS)
  {
    lastUplink = nowMs();
    sendUplinkAndCheckDownlink();
  }

#if USE_POWERDOWN
  // Sleep until the next join retry / uplink is due.
  unsigned long ref = radioJoined ? lastUplink : lastJoinTry;
  unsigned long elapsed = nowMs() - ref;
  if (elapsed < UPLINK_INTERVAL_MS)
  {
    powerDownFor(UPLINK_INTERVAL_MS - elapsed);
  }
#endif
#endif
}
