#include <Arduino.h>
#include <Preferences.h>
#include <RadioLib.h>

// ============================================================================
// LoRaWAN Flame Detector
// Seeed XIAO ESP32-S3 + Wio-SX1262 | KY-026 flame sensor | KY-012 buzzer
// Sensors and Actuator Networks, Rhine-Waal University (HSRW), WS 2026/27
// Muhammad Ans
//
// What it does
//  * Samples the KY-026 analogue output every 20 ms and detects a flame from
//    the lowest reading in each 250 ms window (flames flicker).
//  * Sounds the buzzer immediately and locally - no network round trip.
//  * Sends a 4-byte uplink over LoRaWAN (TTN, EU868) the moment the alarm
//    starts and again when it clears, plus an hourly heartbeat. An alarm that
//    occurs while the radio waits for airtime is queued, not dropped.
//  * Keeps the LoRaWAN session in flash, so after a power cycle it is back
//    online instantly without a new join.
//
// Library: RadioLib 7.5.0 (8.x changed radio.begin() and will not compile).
// Board:   XIAO_ESP32S3, USB CDC On Boot: Enabled.
// Keys:    copy secrets.example.h to secrets.h and paste your TTN keys.
// ============================================================================

// TTN credentials (kJoinEui, kDevEui, kAppKeyHex, kNwkKeyHex) live in
// secrets.h, which is ignored by git. See secrets.example.h.
#include "secrets.h"

// Set to true ONCE to throw away the saved session and force a fresh join,
// then set back to false and upload again.
constexpr bool kForgetSavedSession = false;

// KY-026 AO -> D5. Buzzer transistor driver input -> D7.
constexpr uint8_t kSensorAnalogPin = 6;
constexpr uint8_t kBuzzerDriverPin = 44;
constexpr bool kEnableBuzzer = true;

// Detection tuning. AO is inverted: more flame IR = LOWER count.
constexpr uint16_t kFlameTriggerCount = 250;  // a sample at or below this counts as "flame seen"
constexpr uint8_t kMinFlameSamples = 2;       // flame samples needed inside one window (noise filter)
constexpr uint32_t kWindowMs = 250;           // evaluation window
constexpr uint32_t kAlertHoldMs = 5000;       // alarm stays on this long after the last flame window

constexpr float kRadioTcxoVoltage = 1.8;
constexpr uint8_t kUplinkPort = 10;
constexpr uint8_t kDataRate = 5;              // EU868 DR5 = SF7 BW125
constexpr uint32_t kHeartbeatMs = 60UL * 60 * 1000;
constexpr uint32_t kJoinRetryMs = 60UL * 1000;
constexpr uint32_t kUplinkRetryMs = 15000;
constexpr const char* kStorageNamespace = "san-flame-v5";   // flash namespace for nonces + session

// SX1262 Module arguments: NSS, DIO1, RESET, BUSY.
SX1262 radio = new Module(41, 39, 42, 40);
LoRaWANNode node(&radio, &EU868);
Preferences storage;

bool radioReady = false;
bool alert = false;
bool buzzerOn = false;
bool flameEverSeen = false;
bool sentReading = false;
bool lastSentAlert = false;
bool alertPendingReport = false;   // an alert happened that the dashboard has not seen yet
uint16_t minSinceUplink = 4095;    // lowest window minimum since the last uplink
uint32_t lastFlameAt = 0;
uint32_t lastReportAt = 0;
uint32_t lastUplinkAt = 0;
uint32_t nextJoinAt = 0;
uint32_t nextUplinkAt = 0;

uint32_t windowStart = 0;
uint16_t windowMin = 4095;
uint8_t windowFlameSamples = 0;
uint16_t lastWindowMin = 4095;
bool haveWindow = false;           // true once the first 250 ms window has been evaluated
uint16_t reportMin = 4095;
uint32_t reportSum = 0;
uint16_t reportCount = 0;

uint8_t gAppKey[16];
uint8_t gNwkKey[16];
bool joinAttempted = false;

bool deadlineReached(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

int hexDigit(char digit) {
  if (digit >= '0' && digit <= '9') return digit - '0';
  if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
  if (digit >= 'A' && digit <= 'F') return digit - 'A' + 10;
  return -1;
}

bool parseKey(const char* hex, uint8_t (&key)[16]) {
  if (strlen(hex) != sizeof(key) * 2) return false;
  bool nonzero = false;
  for (size_t i = 0; i < sizeof(key); ++i) {
    const int high = hexDigit(hex[i * 2]);
    const int low = hexDigit(hex[i * 2 + 1]);
    if (high < 0 || low < 0) return false;
    key[i] = static_cast<uint8_t>((high << 4) | low);
    nonzero = nonzero || key[i] != 0;
  }
  return nonzero;
}

void saveNonces() {
  storage.putBytes("nonces", node.getBufferNonces(), RADIOLIB_LORAWAN_NONCES_BUF_SIZE);
}

void saveSession() {
  storage.putBytes("session", node.getBufferSession(), RADIOLIB_LORAWAN_SESSION_BUF_SIZE);
}

void applyRadioSettings() {
  node.setADR(false);
  const int16_t r = node.setDatarate(kDataRate);
  if (r != RADIOLIB_ERR_NONE) Serial.printf("setDatarate failed: %d\n", r);
}

// (Re)load keys and the saved DevNonce counter. Called before every join
// attempt so that nothing left over from a bad join-accept can survive.
bool prepareOtaa() {
  int16_t r = node.beginOTAA(kJoinEui, kDevEui, gNwkKey, gAppKey);
  if (r != RADIOLIB_ERR_NONE) {
    Serial.printf("OTAA configuration failed: %d\n", r);
    return false;
  }
  node.scanGuard = 50;          // wider receive window (RadioLib's documented debug value)
  node.setDutyCycle(true, 0);   // EU868 legal limit: 1 % airtime
  if (storage.isKey("nonces")) {
    uint8_t nonces[RADIOLIB_LORAWAN_NONCES_BUF_SIZE];
    storage.getBytes("nonces", nonces, sizeof(nonces));
    r = node.setBufferNonces(nonces);
    if (r != RADIOLIB_ERR_NONE) Serial.printf("Stored nonces rejected (%d). Starting fresh.\n", r);
  }
  return true;
}

bool initLoRaWAN() {
  if (!parseKey(kAppKeyHex, gAppKey) || !parseKey(kNwkKeyHex, gNwkKey)) {
    Serial.println("LoRaWAN disabled until both TTN keys are set.");
    return false;
  }

  radio.setRfSwitchPins(38, RADIOLIB_NC);   // Wio RF switch: GPIO38 enables the receive path
  int16_t result = radio.begin(
      868.1, 125.0, 9, 7, RADIOLIB_SX126X_SYNC_WORD_PRIVATE,
      10, 8, kRadioTcxoVoltage);
  if (result != RADIOLIB_ERR_NONE) {
    Serial.printf("SX1262 init failed: %d\n", result);
    return false;
  }

  if (!storage.begin(kStorageNamespace, false)) {
    Serial.println("Unable to open LoRaWAN storage.");
    return false;
  }
  if (kForgetSavedSession) {
    storage.remove("session");
    Serial.println("Saved session deleted (kForgetSavedSession = true).");
  }

  if (!prepareOtaa()) return false;

  if (storage.isKey("session")) {
    uint8_t session[RADIOLIB_LORAWAN_SESSION_BUF_SIZE];
    storage.getBytes("session", session, sizeof(session));
    result = node.setBufferSession(session);
    Serial.printf("Saved session %s (%d).\n",
                  result == RADIOLIB_ERR_NONE ? "found" : "rejected", result);
  }

  Serial.println("Wio-SX1262 ready. LoRaWAN 1.1, TCXO 1.8 V.");
  return true;
}

void retryJoin(uint32_t now) {
  if (!deadlineReached(now, nextJoinAt)) return;

  // From the 2nd attempt on, reload keys and DevNonce first. RadioLib 7.5.0
  // reads the revision/JoinNonce of a received join-accept before checking its
  // MIC, so a stray join-accept from another device must not affect the retry.
  if (joinAttempted && !prepareOtaa()) {
    nextJoinAt = millis() + kJoinRetryMs;
    return;
  }
  joinAttempted = true;

  Serial.println("Activating (restore saved session or join TTN)...");
  const int16_t result = node.activateOTAA();
  nextJoinAt = millis() + kJoinRetryMs;
  saveNonces();   // every join attempt uses a DevNonce, success or not

  if (node.isActivated()) {
    applyRadioSettings();
    saveSession();
    sentReading = false;
    nextUplinkAt = millis();
    Serial.println(result == RADIOLIB_LORAWAN_SESSION_RESTORED
                       ? "Session restored from flash - no join needed."
                       : "TTN join complete.");
  } else {
    Serial.printf("TTN join failed: %d (will retry in 60 s)\n", result);
  }
}

void sendReading(uint32_t now, uint16_t sensorValue) {
  if (!deadlineReached(now, nextUplinkAt)) return;

  // Report an alert even if it already cleared while we waited for airtime.
  const bool reportedAlert = alert || alertPendingReport;
  const bool changed = reportedAlert != lastSentAlert;
  const uint32_t elapsed = now - lastUplinkAt;
  if (sentReading && !changed && elapsed < kHeartbeatMs) return;

  // For an alert, send the strongest (lowest) reading seen since the last uplink.
  if (reportedAlert && minSinceUplink < sensorValue) sensorValue = minSinceUplink;
  const bool reportedBuzzer = kEnableBuzzer && reportedAlert;

  // Payload: ADC high byte, ADC low byte, alert, buzzer.
  const uint8_t payload[] = {
      static_cast<uint8_t>(sensorValue >> 8),
      static_cast<uint8_t>(sensorValue),
      static_cast<uint8_t>(reportedAlert),
      static_cast<uint8_t>(reportedBuzzer)
  };

  const int16_t result = node.sendReceive(payload, sizeof(payload), kUplinkPort);
  saveSession();   // frame counter changed, keep flash in sync
  if (result < RADIOLIB_ERR_NONE) {
    nextUplinkAt = millis() + kUplinkRetryMs;
    Serial.printf("Uplink attempt failed: %d\n", result);
    return;
  }

  lastUplinkAt = millis();
  nextUplinkAt = lastUplinkAt;
  lastSentAlert = reportedAlert;
  alertPendingReport = false;
  minSinceUplink = 4095;
  sentReading = true;
  Serial.printf(">> Uplink sent: sensor=%u alert=%d buzzer=%d\n",
                static_cast<unsigned>(sensorValue), reportedAlert, reportedBuzzer);
}

void setup() {
  pinMode(kBuzzerDriverPin, OUTPUT);
  digitalWrite(kBuzzerDriverPin, LOW);   // buzzer silent from the first instruction
  Serial.begin(115200);
  analogReadResolution(12);
  windowStart = millis();
  radioReady = initLoRaWAN();
}

void loop() {
  const uint32_t now = millis();
  const uint16_t sensorRaw = analogRead(kSensorAnalogPin);

  if (sensorRaw < windowMin) windowMin = sensorRaw;
  if (sensorRaw <= kFlameTriggerCount) windowFlameSamples++;
  if (sensorRaw < reportMin) reportMin = sensorRaw;
  reportSum += sensorRaw;
  reportCount++;

  if (now - windowStart >= kWindowMs) {
    lastWindowMin = windowMin;
    haveWindow = true;
    if (windowMin < minSinceUplink) minSinceUplink = windowMin;
    if (windowFlameSamples >= kMinFlameSamples) {
      lastFlameAt = now;
      flameEverSeen = true;
    }
    windowStart = now;
    windowMin = 4095;
    windowFlameSamples = 0;
  }

  // Local alarm: instant, independent of the radio.
  alert = flameEverSeen && (now - lastFlameAt < kAlertHoldMs);
  if (alert) alertPendingReport = true;
  buzzerOn = kEnableBuzzer && alert;
  digitalWrite(kBuzzerDriverPin, buzzerOn ? HIGH : LOW);

  if (now - lastReportAt >= 1000) {
    lastReportAt = now;
    const unsigned avg = reportCount ? reportSum / reportCount : 0;
    long waitS = -1;   // -1 = not joined yet
    if (radioReady && node.isActivated()) waitS = (long)(node.timeUntilUplink() / 1000);
    Serial.printf("AO avg=%u min=%u alert=%d buzzer=%d next_uplink_in=%lds%s\n",
                  avg, static_cast<unsigned>(reportMin), alert, buzzerOn, waitS,
                  alertPendingReport ? " (alert queued)" : "");
    reportMin = 4095;
    reportSum = 0;
    reportCount = 0;
  }

  if (radioReady) {
    if (node.isActivated()) {
      // Wait for the first complete window so the first uplink after boot
      // carries a real reading, not the 4095 start value.
      if (haveWindow && node.timeUntilUplink() == 0) sendReading(now, lastWindowMin);
    } else {
      retryJoin(now);
    }
  }

  delay(20);
}
