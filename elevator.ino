#include <Servo.h>
#include <LiquidCrystal.h>

// ==========================================
// 1. 硬體腳位定義 (完全沿用原本接線)
// ==========================================
LiquidCrystal lcd(10, 11, 12, 13, A0, A1);

const int trigPin     = 2;  // 超音波 Trig (防夾光柵)
const int echoPin     = 3;  // 超音波 Echo
const int enterBtnPin = 4;  // 乘客進入按鈕 (INPUT_PULLUP)
const int exitBtnPin  = 5;  // 乘客離開按鈕 (INPUT_PULLUP)
const int servoPin    = 6;  // 伺服馬達 (電梯自動門)
const int buzzerPin   = 7;  // 蜂鳴器
const int redLedPin   = 8;  // 紅燈 (關門 / 超載警報)
const int greenLedPin = 9;  // 綠燈 (開門 / 允許通行)

// 74HC4511 BCD 解碼器腳位 (顯示目前電梯內人數)
const int bcdPins[4] = {A2, A3, A4, A5};

// ==========================================
// 2. 系統參數與變數宣告
// ==========================================
Servo doorServo;
const int maxPeople     = 9;    // 電梯最大乘載人數 9 人 (對應單顆七段顯示器)
const int avgWeight     = 70;   // 模擬每位乘客平均重量 (kg)
const int maxWeight     = maxPeople * avgWeight; // 最大載重 (630kg)
int currentPeople       = 0;    // 目前電梯內人數 (初始為 0 人)
const int sensorDist    = 20;   // 門口防夾感測距離門檻 (cm)

// 樓層追蹤參數
const int minFloor      = 1;    // 最低樓層
const int maxFloor      = 5;    // 最高樓層
int currentFloor        = 1;    // 目前所在樓層 (初始為 1F)
bool goingUp            = true; // 移動方向 (true=上行, false=下行)

// 自動關門與連續進出計時參數
bool doorOpen           = false; // 目前門是否開著
unsigned long doorTimer = 0;     // 記錄最後一次進出/操作的時間
const unsigned long autoCloseDelay = 3000; // 最後一人進出後，等待 3 秒沒新動作才關門

// ==========================================
// 3. 初始化設定
// ==========================================
void setup() {
  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);

  pinMode(enterBtnPin, INPUT_PULLUP);
  pinMode(exitBtnPin, INPUT_PULLUP);

  pinMode(buzzerPin, OUTPUT);
  pinMode(redLedPin, OUTPUT);
  pinMode(greenLedPin, OUTPUT);

  for (int i = 0; i < 4; i++) {
    pinMode(bcdPins[i], OUTPUT);
  }

  // 初始化電梯門為關閉狀態 (0度)
  doorServo.attach(servoPin);
  doorServo.write(0);

  // LCD 開機畫面
  lcd.begin(16, 2);
  lcd.print("Smart Elevator");
  lcd.setCursor(0, 1);
  lcd.print("Max 9P / 630kg");

  update7Seg(currentPeople);
  delay(1500);

  updateDisplay();
  digitalWrite(redLedPin, HIGH);
  digitalWrite(greenLedPin, LOW);
}

// ==========================================
// 4. 主程式迴圈
// ==========================================
void loop() {
  long distance = readDistance();

  // --- 偵測乘客進入 ---
  if (digitalRead(enterBtnPin) == LOW) {
    delay(50); // 防彈跳
    if (digitalRead(enterBtnPin) == LOW) {
      if (currentPeople < maxPeople) {
        handleEnter();
      } else {
        overloadAlarm(); // 觸發超載警報
      }
      while (digitalRead(enterBtnPin) == LOW) delay(10); // 等待放開按鈕
    }
  }

  // --- 偵測乘客離開 ---
  if (digitalRead(exitBtnPin) == LOW) {
    delay(50); // 防彈跳
    if (digitalRead(exitBtnPin) == LOW) {
      handleExit();
      while (digitalRead(exitBtnPin) == LOW) delay(10); // 等待放開按鈕
    }
  }

  // --- 門開著時的自動關門與防夾邏輯 ---
  if (doorOpen) {
    // 1. 若門口有人擋住 (距離 < 20cm)，不斷重置關門倒數並提醒
    if (distance > 0 && distance < sensorDist) {
      doorTimer = millis(); // 有人擋住就重新計算 3 秒
      lcd.setCursor(0, 1);
      lcd.print("Hold! Obstacle! ");
      tone(buzzerPin, 1000, 80);
      delay(300);
    }
    // 2. 若無人阻擋，且距離最後一次進出已超過 3 秒 -> 關門並出發
    else if (millis() - doorTimer >= autoCloseDelay) {
      closeDoor();
      if (currentPeople > 0) {
        moveToNextFloor();
      }
      updateDisplay();
    }
  }
  // --- 待機 (關門) 時的門口障礙物提醒 ---
  else {
    if (distance > 0 && distance < sensorDist) {
      lcd.setCursor(0, 1);
      lcd.print("Door Obstacle!  ");
    } else {
      updateDisplay();
    }
  }

  delay(50);
}

// ==========================================
// 5. 自訂功能函式
// ==========================================

long readDistance() {
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  long duration = pulseIn(echoPin, HIGH, 30000);
  if (duration == 0) return 999;
  return duration * 0.034 / 2;
}

void update7Seg(int num) {
  for (int i = 0; i < 4; i++) {
    digitalWrite(bcdPins[i], (num >> i) & 1);
  }
}

void openDoor() {
  if (!doorOpen) {
    digitalWrite(redLedPin, LOW);
    digitalWrite(greenLedPin, HIGH);
    doorServo.write(90); // 開門
    doorOpen = true;
  }
  doorTimer = millis(); // 每次有人進出，都把關門倒數重新設為 3 秒
}

void closeDoor() {
  doorServo.write(0); // 關門
  digitalWrite(greenLedPin, LOW);
  digitalWrite(redLedPin, HIGH);
  doorOpen = false;
}

/**
 * 處理乘客進入 (可於同樓層連續按壓)
 */
void handleEnter() {
  openDoor();
  currentPeople++;
  update7Seg(currentPeople);

  tone(buzzerPin, 880, 100);
  lcd.setCursor(0, 0);
  lcd.print(String(currentFloor) + "F In! Load:" + String(currentPeople * avgWeight) + "kg ");
  lcd.setCursor(0, 1);
  lcd.print("Wait 3s to go...");
}

/**
 * 處理乘客離開 (含空車防呆，可於同樓層連續按壓)
 */
void handleExit() {
  if (currentPeople > 0) {
    openDoor();
    currentPeople--;
    update7Seg(currentPeople);

    tone(buzzerPin, 1200, 100);
    lcd.setCursor(0, 0);
    lcd.print(String(currentFloor) + "F Out! Ppl:" + String(currentPeople) + "    ");
    lcd.setCursor(0, 1);
    lcd.print("Wait 3s to go...");
  } else {
    lcd.setCursor(0, 1);
    lcd.print("Elevator Empty! ");
    alarmBeep(2, 400);
    delay(600);
  }
}

/**
 * 真正的樓層追蹤與移動動畫 (1F ~ 5F 自動往返)
 */
void moveToNextFloor() {
  int fromFloor = currentFloor;

  // 檢查是否到達頂樓或一樓，自動切換上下行方向
  if (goingUp && currentFloor >= maxFloor) {
    goingUp = false;
  } else if (!goingUp && currentFloor <= minFloor) {
    goingUp = true;
  }

  int targetFloor = goingUp ? (currentFloor + 1) : (currentFloor - 1);

  lcd.clear();
  lcd.setCursor(0, 0);
  if (goingUp) {
    lcd.print("Up: " + String(fromFloor) + "F -> " + String(targetFloor) + "F ^  ");
  } else {
    lcd.print("Down: " + String(fromFloor) + "F -> " + String(targetFloor) + "F v");
  }

  const char* dots[4] = {
    "Moving          ",
    "Moving.         ",
    "Moving..        ",
    "Moving...       "
  };

  for (int i = 0; i < 4; i++) {
    lcd.setCursor(0, 1);
    lcd.print(dots[i]);
    delay(400); // 移動動畫速度 (總計約 1.6 秒)
  }

  // 更新目前所在樓層並發出到達提示音
  currentFloor = targetFloor;
  lcd.setCursor(0, 1);
  lcd.print("Arrived at " + String(currentFloor) + "F!  ");
  tone(buzzerPin, 1046, 150); // C6 到達提示音
  delay(600);
}

/**
 * 超載警報：紅燈閃爍 + 急促低音警報
 */
void overloadAlarm() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("!! OVERLOAD !!  ");
  lcd.setCursor(0, 1);
  lcd.print("MAX " + String(maxWeight) + "kg / " + String(maxPeople) + "P   ");

  for (int i = 0; i < 4; i++) {
    digitalWrite(redLedPin, LOW);
    tone(buzzerPin, 400, 150);
    delay(200);
    digitalWrite(redLedPin, HIGH);
    delay(200);
  }

  // 若門開著，超載警報結束後重置計時器避免瞬間關門
  if (doorOpen) {
    doorTimer = millis();
  }
}

void alarmBeep(int times, int freq) {
  for (int i = 0; i < times; i++) {
    tone(buzzerPin, freq, 120);
    delay(180);
  }
}

void updateDisplay() {
  int currentWeight = currentPeople * avgWeight;
  // 第一行固定 16 字元寬度，避免殘留字元
  lcd.setCursor(0, 0);
  lcd.print(String(currentFloor) + "F " + String(currentPeople) + "/" + String(maxPeople) + "P " + String(currentWeight) + "kg     ");

  lcd.setCursor(0, 1);
  if (currentPeople >= maxPeople) {
    lcd.print("Status: FULL!   ");
  } else {
    lcd.print("Status: SAFE    ");
  }
}