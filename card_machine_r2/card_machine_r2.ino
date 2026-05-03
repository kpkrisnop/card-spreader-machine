#include <NimBLEDevice.h>
#include <Preferences.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Fonts/FreeSansBold12pt7b.h>

// Required library: h2zero/NimBLE-Arduino (via Arduino Library Manager)

#define MOTOR_A_PWM   32
#define MOTOR_A_IN1   25
#define MOTOR_A_IN2   33
#define MOTOR_B_PWM   14
#define MOTOR_B_IN1   26
#define MOTOR_B_IN2   27
#define MOTOR_C_EN    13
#define MOTOR_A_ENC_A 16
#define MOTOR_A_ENC_B 17
#define MOTOR_B_ENC_A 18
#define MOTOR_B_ENC_B 19
#define V_BATT        34

#define WHOLE_REV 1159  // encoder ticks per full turntable revolution

#define SERVICE_UUID  "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CMD_UUID      "beb5483e-36e1-4688-b7f5-ea07361b26a8"
#define SETTINGS_UUID "cba1d466-344c-4be3-ab3f-189f80dd7518"
#define STATUS_UUID   "f27b53ad-c63d-49a0-8c0f-9f297e6cc520"

#define SCREEN_WIDTH   128
#define SCREEN_HEIGHT  32
#define OLED_RESET     -1
#define SCREEN_ADDRESS 0x3C

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// 'rounded_triangle', 16x28px
const unsigned char epd_bitmap_rounded_triangle[] PROGMEM = {
  0x00, 0x0e, 0x00, 0x1f, 0x00, 0x3f, 0x00, 0x7f, 0x00, 0xff, 0x01, 0xff,
  0x03, 0xff, 0x07, 0xff, 0x0f, 0xff, 0x1f, 0xff, 0x3f, 0xff, 0x7f, 0xff,
  0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0xff, 0x3f, 0xff,
  0x1f, 0xff, 0x0f, 0xff, 0x07, 0xff, 0x03, 0xff, 0x01, 0xff, 0x00, 0xff,
  0x00, 0x7f, 0x00, 0x3f, 0x00, 0x1f, 0x00, 0x0e
};

class OledDisplay {
public:
  void advertising() {
    display.clearDisplay();
    display.setTextColor(WHITE);
    display.setTextSize(1);
    display.setCursor(4, 6);
    display.println("Waiting for host...");
    display.setCursor(22, 18);
    display.print("CardMachine");
    display.display();
  }

  void connected() {
    display.clearDisplay();
    display.setTextColor(WHITE);
    display.setTextSize(1);
    display.setCursor(14, 12);
    display.println("Host connected!");
    display.display();
    delay(1000);
  }

  void homeScreen(int cardNum, int dir) {
    display.clearDisplay();
    display.setTextColor(WHITE);
    display.setTextSize(1);
    display.setCursor(0, 4);
    display.print("cards: " + String(cardNum));
    display.setCursor(0, 20);
    display.print("dir: " + String(dir == 1 ? "CW" : "CCW"));
    display.display();
  }

  void dealingScreen(int remaining) {
    display.clearDisplay();
    display.drawBitmap(2, 2, epd_bitmap_rounded_triangle, 16, 28, 1);
    display.setTextColor(WHITE);
    display.setTextSize(3);
    display.setCursor(84, 6);
    display.println(remaining);
    display.display();
    display.invertDisplay(false);
  }

  void doneScreen(float timeSec) {
    display.clearDisplay();
    display.setTextColor(WHITE);
    display.setTextSize(1);
    display.setCursor(12, 14);
    display.print("Done in " + String(timeSec) + " sec");
    display.display();
    delay(3000);
  }
};

OledDisplay oled;

volatile int motAPos = 0;
volatile int motBPos = 0;
int carded = 0;
int deltaPos = 0;

float Kp, Ki, Kd;
int startOffset, startSpeed;
uint8_t feederSpeed;

volatile bool dealPending = false;
volatile uint8_t pendingCards = 0;
volatile int8_t pendingDir = 1;
bool dealing = false;

NimBLECharacteristic* pStatusChar = nullptr;
NimBLEServer* pServer = nullptr;
Preferences prefs;

void loadSettings() {
  prefs.begin("settings", true);
  Kp          = prefs.getFloat("Kp", 0.2f);
  Ki          = prefs.getFloat("Ki", 0.02f);
  Kd          = prefs.getFloat("Kd", 0.5f);
  startOffset  = prefs.getInt("startOffset", 130);
  startSpeed   = prefs.getInt("startSpeed", 180);
  feederSpeed  = (uint8_t)prefs.getUInt("feederSpeed", 255);
  prefs.end();
}

void saveSettings() {
  prefs.begin("settings", false);
  prefs.putFloat("Kp", Kp);
  prefs.putFloat("Ki", Ki);
  prefs.putFloat("Kd", Kd);
  prefs.putInt("startOffset", startOffset);
  prefs.putInt("startSpeed", startSpeed);
  prefs.putUInt("feederSpeed", feederSpeed);
  prefs.end();
}

uint8_t batteryPercent() {
  int raw = analogRead(V_BATT);
  int pct = (int)ceil((100.0f / 677.0f) * raw - 317.0f);
  return (uint8_t)constrain(pct, 0, 100);
}

void notifyStatus(uint8_t type, uint8_t value) {
  if (!pStatusChar || !pServer || pServer->getConnectedCount() == 0) return;
  uint8_t msg[2] = {type, value};
  pStatusChar->setValue(msg, 2);
  pStatusChar->notify();
}

void notifyLogRow(const char* row) {
  if (!pStatusChar || !pServer || pServer->getConnectedCount() == 0) return;
  size_t len = strlen(row);
  if (len > 20) len = 20;  // cap at BLE default MTU payload
  uint8_t buf[21];
  buf[0] = 0x03;  // STATUS_LOG type
  memcpy(buf + 1, row, len);
  pStatusChar->setValue(buf, 1 + len);
  pStatusChar->notify();
  delay(25);  // allow BLE stack to flush before next notify
}

// Forward declarations
void bigDeal(int cardNum, int dir);
void driveMotorA(int dir, int power);
void driveMotorB(int dir, int power);
void driveMotorC(uint8_t speed);
void dealCard(int dir);

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo) override {
    oled.connected();
    oled.homeScreen(pendingCards > 0 ? pendingCards : 13, pendingDir);
  }
  void onDisconnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo, int reason) override {
    NimBLEDevice::startAdvertising();
    oled.advertising();
  }
};

class CommandCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* pChar, NimBLEConnInfo& connInfo) override {
    if (dealing || dealPending) return;
    std::string data = pChar->getValue();
    if (data.length() < 2) return;
    uint8_t cards = (uint8_t)data[0];
    int8_t dir    = (int8_t)data[1];
    if (cards < 1 || cards > 13) return;
    if (dir != 1 && dir != -1) return;
    pendingCards = cards;
    pendingDir   = dir;
    dealPending  = true;
  }
};

class SettingsCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* pChar, NimBLEConnInfo& connInfo) override {
    std::string data = pChar->getValue();
    if (data.length() < 16) return;
    memcpy(&Kp, &data[0], 4);
    memcpy(&Ki, &data[4], 4);
    memcpy(&Kd, &data[8], 4);
    int16_t off;
    memcpy(&off, &data[12], 2);
    startOffset = off;
    startSpeed  = (uint8_t)data[14];
    feederSpeed = (uint8_t)data[15];
    Serial.printf("[BLE] Kp=%.4f Ki=%.4f Kd=%.4f startOffset=%d startSpeed=%d feederSpeed=%d\n",
      Kp, Ki, Kd, startOffset, startSpeed, feederSpeed);
    saveSettings();
  }
};

void setup() {
  Serial.begin(115200);

  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("SSD1306 allocation failed"));
    for (;;);
  }

  loadSettings();
  Serial.printf("[NVS] Kp=%.4f Ki=%.4f Kd=%.4f startOffset=%d startSpeed=%d\n",
    Kp, Ki, Kd, startOffset, startSpeed);
  oled.advertising();

  pinMode(MOTOR_A_PWM, OUTPUT);
  pinMode(MOTOR_A_IN1, OUTPUT);
  pinMode(MOTOR_A_IN2, OUTPUT);
  pinMode(MOTOR_B_PWM, OUTPUT);
  pinMode(MOTOR_B_IN1, OUTPUT);
  pinMode(MOTOR_B_IN2, OUTPUT);
  pinMode(MOTOR_C_EN, OUTPUT);
  pinMode(MOTOR_A_ENC_A, INPUT);
  pinMode(MOTOR_A_ENC_B, INPUT);
  pinMode(MOTOR_B_ENC_A, INPUT);
  pinMode(MOTOR_B_ENC_B, INPUT);

  attachInterrupt(digitalPinToInterrupt(MOTOR_A_ENC_A), readEncoderA, RISING);
  attachInterrupt(digitalPinToInterrupt(MOTOR_B_ENC_A), readEncoderB, RISING);

  NimBLEDevice::init("CardMachine");
  pServer = NimBLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  NimBLEService* pService = pServer->createService(SERVICE_UUID);

  NimBLECharacteristic* pCmdChar = pService->createCharacteristic(
    CMD_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
  );
  pCmdChar->setCallbacks(new CommandCallbacks());

  NimBLECharacteristic* pSettChar = pService->createCharacteristic(
    SETTINGS_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
  );
  pSettChar->setCallbacks(new SettingsCallbacks());

  pStatusChar = pService->createCharacteristic(STATUS_UUID, NIMBLE_PROPERTY::NOTIFY);

  pService->start();

  NimBLEAdvertising* pAdv = NimBLEDevice::getAdvertising();
  pAdv->addServiceUUID(SERVICE_UUID);
  NimBLEDevice::startAdvertising();
  Serial.println("BLE advertising as CardMachine");
}

void loop() {
  static unsigned long lastBattTime = 0;
  if (millis() - lastBattTime >= 60000) {
    lastBattTime = millis();
    notifyStatus(0x02, batteryPercent());
  }

  if (dealPending) {
    dealPending = false;
    dealing = true;
    bigDeal(pendingCards, pendingDir);
    dealing = false;
    notifyStatus(0x01, 0x00);
    oled.homeScreen(pendingCards, pendingDir);
  }
}

IRAM_ATTR void readEncoderA() {
  if (digitalRead(MOTOR_A_ENC_B)) motAPos++;
  else motAPos--;
}

IRAM_ATTR void readEncoderB() {  // Motor B encoder ISR
  if (digitalRead(MOTOR_B_ENC_B)) motBPos++;
  else motBPos--;
}

void driveMotorA(int dir, int power) {
  power = constrain(power, 0, 255);
  if (dir == 1) {
    digitalWrite(MOTOR_A_IN1, LOW);
    digitalWrite(MOTOR_A_IN2, HIGH);
    analogWrite(MOTOR_A_PWM, power);
  } else if (dir == -1) {
    digitalWrite(MOTOR_A_IN1, HIGH);
    digitalWrite(MOTOR_A_IN2, LOW);
    analogWrite(MOTOR_A_PWM, power);
  } else {
    // BRAKE
    digitalWrite(MOTOR_A_IN1, HIGH);
    digitalWrite(MOTOR_A_IN2, HIGH);
  }
}

void driveMotorB(int dir, int power) {
  power = constrain(power, 0, 255);
  if (dir == 1) {
    // CW
    digitalWrite(MOTOR_B_IN1, LOW);
    digitalWrite(MOTOR_B_IN2, HIGH);
    analogWrite(MOTOR_B_PWM, power);
  } else if (dir == -1) {
    // CCW
    digitalWrite(MOTOR_B_IN1, HIGH);
    digitalWrite(MOTOR_B_IN2, LOW);
    analogWrite(MOTOR_B_PWM, power);
  } else {
    // BRAKE
    digitalWrite(MOTOR_B_IN1, HIGH);
    digitalWrite(MOTOR_B_IN2, HIGH);
  }
}

void driveMotorC(uint8_t speed) {
  analogWrite(MOTOR_C_EN, speed);
}

void dealCard(int dir) {
  motAPos = 0;
  while (motAPos < 150) {
    driveMotorA(1, 255);
    vTaskDelay(2);
  }
  
  driveMotorA(-1, 255);
  delay(100);
  
  // Measure how far turntable is from ideal position for this card
  deltaPos = ((int)ceil(WHOLE_REV / 4.0) * carded * dir) - motBPos;

  driveMotorA(0, 0);
  // delay(50);

  motAPos = 0;
}

void bigDeal(int cardNum, int dir) {
  carded = 0;
  int motBSpeed = startSpeed;
  float u = 0;
  float integral = 0;
  float prevDeltaPos = 0;

  // PID debug log — one entry per card fired (max 13 cards × 4 players = 52)
  int   logError[52];
  float logOutput[52];
  int   logSpeed[52];
  int   logIdx = 0;

  oled.dealingScreen(cardNum);
  driveMotorC(feederSpeed);

  // Warmup: one full revolution to bring turntable up to speed and stabilize PID


  motBPos = 0;
  while (motBPos * dir < WHOLE_REV - startOffset) {
    driveMotorB(dir, motBSpeed);
    vTaskDelay(2);
  }

  // Shift origin backward by startOffset ticks so the turntable reaches
  // position 0 (first card target) exactly when the shooter arm finishes
  // extending (~130 encoder ticks at full speed). Set startOffset ≈ arm latency.
  motBPos = -(startOffset * dir);

  unsigned long startT = millis();

  while (carded < cardNum * 4) {
    dealCard(dir);

    u = Kp * deltaPos + Ki * integral + Kd * (deltaPos - prevDeltaPos);
    prevDeltaPos = deltaPos;
    integral += deltaPos;
    motBSpeed = startSpeed + (int)(ceil(u) * dir);

    logError[logIdx]  = deltaPos;
    logOutput[logIdx] = u;
    logSpeed[logIdx]  = motBSpeed;
    logIdx++;

    driveMotorB(dir, motBSpeed);
    carded++;

    if (carded % 4 == 0) {
      oled.dealingScreen(cardNum - carded / 4);
    }
  }

  // Graduated slow-down: complete the final revolution smoothly
  while (motBPos * dir < cardNum * WHOLE_REV + 580) {
    driveMotorB(dir, motBSpeed);
    vTaskDelay(2);
  }
  while (motBPos * dir < cardNum * WHOLE_REV + 870) {
    driveMotorB(dir, 128);
    vTaskDelay(2);
  }
  while (motBPos * dir < (cardNum + 1) * WHOLE_REV) {
    driveMotorB(dir, 64);
    vTaskDelay(2);
  }

  driveMotorB(0, 0);
  driveMotorC(0);  // 0 = off

  float elapsed = (float)(millis() - startT) / 1000.0f;

  // Send PID log over BLE as type-0x03 notifications (one row per notify)
  char row[24];
  snprintf(row, sizeof(row), "#cards:%d,dir:%d,t:%.1fs", cardNum, dir, elapsed);
  notifyLogRow(row);
  notifyLogRow("card,err,pid,spd");
  for (int i = 0; i < logIdx; i++) {
    snprintf(row, sizeof(row), "%d,%d,%.1f,%d", i + 1, logError[i], logOutput[i], logSpeed[i]);
    notifyLogRow(row);
  }

  oled.doneScreen(elapsed);
}
