#include <WiFi.h>
#include <PubSubClient.h>
#include <SPI.h>
#include <MFRC522.h>

const char* ssid = "LAWAR PLEK GANAS";
const char* wifi_pass = "1122334455";

const char* mqtt_host = "broker.emqx.io";
const int   mqtt_port = 1883;
const char* mqtt_user = "";
const char* mqtt_pass = "";

#define TOPIC_PREFIX   "gusalit/gate"
#define TOPIC_CMD      TOPIC_PREFIX "/cmd"
#define TOPIC_STATUS   TOPIC_PREFIX "/status"
#define TOPIC_ACCESS   TOPIC_PREFIX "/access"
#define TOPIC_RFID     TOPIC_PREFIX "/rfid"
#define TOPIC_LOCK     TOPIC_PREFIX "/lock"

#define SS_PIN      5
#define RST_PIN     22
#define SERVO_PIN   13
#define LED_HIJAU   32
#define LED_MERAH   33
#define BUZZER_PIN  25

#define SERVO_FREQ  50
#define SERVO_RES   16

#define BUZZ_BASE_FREQ 2000
#define BUZZ_RES       8

WiFiClient espClient;
PubSubClient client(espClient);
MFRC522 rfid(SS_PIN, RST_PIN);

const char* allowedUIDs[] = {
  "77 97 35 02",
  "04 0E 45 EA",
  "05 81 25 1D"
};
const int TOTAL_UID = sizeof(allowedUIDs) / sizeof(allowedUIDs[0]);

bool gateOpen = false;
bool isLocked = false;

const int ANGLE_OPEN  = 20;
const int ANGLE_CLOSE = 120;

int failCount = 0;
const int FAIL_LIMIT = 3;

void toneBuzz(int freq, int ms) {
  ledcWriteTone(BUZZER_PIN, freq);
  delay(ms);
  ledcWriteTone(BUZZER_PIN, 0);
}
void beepGranted() { toneBuzz(2000, 120); delay(80); toneBuzz(2000, 120); }
void beepDenied()  { toneBuzz(500, 500); }
void beepClick()   { toneBuzz(1500, 80); }
void beepLocked()  { toneBuzz(800, 80); delay(60); toneBuzz(800, 80); delay(60); toneBuzz(800, 80); }

const int SERVO_MIN_US = 600;
const int SERVO_MAX_US = 2400;

bool servoAttached = false;
int  servoPos = ANGLE_CLOSE;

uint32_t usToDuty(int us) {
  return (uint32_t)((((uint64_t)us) * ((1 << SERVO_RES) - 1)) / 20000);
}

void servoAttachIfNeeded() {
  if (!servoAttached) {
    ledcAttach(SERVO_PIN, SERVO_FREQ, SERVO_RES);
    servoAttached = true;
    delay(20);
  }
}

void servoDetachIfIdle() {
  if (servoAttached) {
    ledcDetach(SERVO_PIN);
    servoAttached = false;
  }
}

void servoWriteAngle(int angle) {
  angle = constrain(angle, 0, 180);
  int us = SERVO_MIN_US + (int)((SERVO_MAX_US - SERVO_MIN_US) * (angle / 180.0));
  us = constrain(us, SERVO_MIN_US, SERVO_MAX_US);
  ledcWrite(SERVO_PIN, usToDuty(us));
}

void servoMoveTo(int target, int stepDelayMs = 10) {
  servoAttachIfNeeded();
  target = constrain(target, 0, 180);
  servoPos = constrain(servoPos, 0, 180);

  if (servoPos == target) {
    delay(120);
    servoDetachIfIdle();
    return;
  }

  int step = (target > servoPos) ? 1 : -1;

  for (int a = servoPos; (step > 0) ? (a <= target) : (a >= target); a += step) {
    servoWriteAngle(a);
    delay(stepDelayMs);
    client.loop();
  }

  servoPos = target;
  servoWriteAngle(servoPos);
  delay(250);
  servoDetachIfIdle();
}

void publishLockStatus() {
  client.publish(TOPIC_LOCK, isLocked ? "LOCKED" : "UNLOCKED", true);
}

void setLock(bool lockState) {
  isLocked = lockState;

  if (isLocked) {
    servoMoveTo(ANGLE_CLOSE, 10);
    gateOpen = false;
    digitalWrite(LED_HIJAU, LOW);
    digitalWrite(LED_MERAH, HIGH);
    client.publish(TOPIC_STATUS, "CLOSED", true);
  }

  publishLockStatus();
}

void setGateOpen(bool open) {
  gateOpen = open;
  digitalWrite(LED_HIJAU, open);
  digitalWrite(LED_MERAH, !open);
  client.publish(TOPIC_STATUS, open ? "OPEN" : "CLOSED", true);
}

void autoLockBecauseDenied() {
  client.publish(TOPIC_ACCESS, "AUTO_LOCK", false);
  beepLocked();
  setLock(true);
  failCount = 0;
}

void connectWiFi() {
  WiFi.begin(ssid, wifi_pass);
  while (WiFi.status() != WL_CONNECTED) delay(500);
}

void reconnectMQTT() {
  while (!client.connected()) {
    bool ok;
    if (strlen(mqtt_user) > 0) ok = client.connect("ESP32-GATE", mqtt_user, mqtt_pass);
    else                       ok = client.connect("ESP32-GATE");

    if (ok) {
      client.subscribe(TOPIC_CMD);
      client.publish(TOPIC_STATUS, gateOpen ? "OPEN" : "CLOSED", true);
      publishLockStatus();
    } else {
      delay(2000);
    }
  }
}

bool isAllowedUID(const char* uidStr) {
  for (int i = 0; i < TOTAL_UID; i++) {
    if (strcmp(uidStr, allowedUIDs[i]) == 0) return true;
  }
  return false;
}

void callback(char* topic, byte* payload, unsigned int length) {
  String msg = "";
  for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];
  msg.trim();
  msg.toUpperCase();

  if (String(topic) == TOPIC_CMD) {

    if (msg == "LOCK") {
      beepClick();
      setLock(true);
      failCount = 0;
      return;
    }

    if (msg == "UNLOCK") {
      beepClick();
      setLock(false);
      failCount = 0;
      return;
    }

    if (isLocked) {
      beepLocked();
      client.publish(TOPIC_ACCESS, "LOCK_ACTIVE", false);
      return;
    }

    if (msg == "OPEN") {
      beepClick();
      servoMoveTo(ANGLE_OPEN, 10);
      setGateOpen(true);
    } else if (msg == "CLOSE") {
      beepClick();
      servoMoveTo(ANGLE_CLOSE, 10);
      setGateOpen(false);
    } else if (msg == "TOGGLE") {
      beepClick();
      if (gateOpen) {
        servoMoveTo(ANGLE_CLOSE, 10);
        setGateOpen(false);
      } else {
        servoMoveTo(ANGLE_OPEN, 10);
        setGateOpen(true);
      }
    }
  }
}

void setup() {
  Serial.begin(9600);

  pinMode(LED_HIJAU, OUTPUT);
  pinMode(LED_MERAH, OUTPUT);

  ledcAttach(BUZZER_PIN, BUZZ_BASE_FREQ, BUZZ_RES);

  servoPos = ANGLE_CLOSE;
  servoMoveTo(ANGLE_CLOSE, 10);
  setGateOpen(false);

  SPI.begin();
  rfid.PCD_Init();

  connectWiFi();
  client.setServer(mqtt_host, mqtt_port);
  client.setCallback(callback);

  setLock(false);
  failCount = 0;

  beepClick(); delay(80); beepClick();
}

void loop() {
  if (!client.connected()) reconnectMQTT();
  client.loop();

  if (isLocked) { delay(20); return; }

  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  char uidStr[20];
  snprintf(uidStr, sizeof(uidStr), "%02X %02X %02X %02X",
           rfid.uid.uidByte[0], rfid.uid.uidByte[1],
           rfid.uid.uidByte[2], rfid.uid.uidByte[3]);

  client.publish(TOPIC_RFID, uidStr);

  if (isAllowedUID(uidStr)) {
    client.publish(TOPIC_ACCESS, "GRANTED");
    beepGranted();
    failCount = 0;

    if (gateOpen) {
      servoMoveTo(ANGLE_CLOSE, 10);
      setGateOpen(false);
    } else {
      servoMoveTo(ANGLE_OPEN, 10);
      setGateOpen(true);
    }

  } else {
    client.publish(TOPIC_ACCESS, "DENIED");
    beepDenied();
    failCount++;

    digitalWrite(LED_MERAH, HIGH); delay(200);
    digitalWrite(LED_MERAH, LOW);  delay(200);
    setGateOpen(false);

    if (failCount >= FAIL_LIMIT) {
      autoLockBecauseDenied();
    }
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();

  delay(300);
}
