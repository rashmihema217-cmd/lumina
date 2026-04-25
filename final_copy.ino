// ============================================================
//   LUMINA — Mosquito Breeding Alert System + Blynk IoT
// ============================================================

#define BLYNK_TEMPLATE_ID    "TMPL3zDKd9cse"
#define BLYNK_TEMPLATE_NAME  "led blink"
#define BLYNK_AUTH_TOKEN     "j3CsJhAkaG5i93y2wNn0vluhcSXcsQ-Y"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include "DHT.h"

// -------- WIFI CREDENTIALS --------
char ssid[] = "Hii";
char pass[] = "Amulyac@123";

// -------- PIN DEFINITIONS --------
#define DHTPIN          4
#define DHTTYPE         DHT11
#define VIBRATION_PIN   25
#define LDR_PIN         35
#define WATER_PIN       33
#define TURBIDITY_PIN   34
#define BUZZER_PIN      26

DHT dht(DHTPIN, DHTTYPE);
BlynkTimer timer;

// -------- WATER SENSOR --------
#define WATER_THRESHOLD       400
#define STAGNANT_READINGS     5
#define STAGNANT_VARIANCE     150
#define STAGNANT_DELAY_MS     300

// -------- VIBRATION --------
#define VIBRATION_WINDOW_MS     10000
#define MIN_VIBRATION_MS        200
#define MAX_VIBRATION_MS        8000

// -------- LDR --------
#define LDR_FAVOURABLE_MIN    1500

// -------- TURBIDITY --------
#define TURBIDITY_HIGH        3000
#define TURBIDITY_MID         1800

// -------- MOSQUITO THRESHOLDS --------
#define TEMP_MIN   20.0
#define TEMP_MAX   35.0
#define HUM_MIN    50.0
#define HUM_MAX    80.0

// -------- STAGNATION TIMER --------
#define STAGNANT_ALERT_MS    120000

// -------- BUZZER --------
#define BUZZ_SHORT    200
#define BUZZ_LONG     600
#define BUZZ_PAUSE    200

// -------- VARIABLES --------
bool waterDetected    = false;
bool isStagnant       = false;
bool ldrFavourable    = false;
bool tempFavourable   = false;
bool humidFavourable  = false;
bool turbidityRisky   = false;
bool buzzerActive     = false;

unsigned long stagnantSince      = 0;
bool stagnantTimerRunning        = false;

// ================================================================
//   BUILT-IN RTC
// ================================================================
void setInternalRTC() {
  struct tm t;
  t.tm_hour = 10; t.tm_min = 30; t.tm_sec = 0;
  t.tm_mday = 25; t.tm_mon  = 3; t.tm_year = 126;
  t.tm_isdst = -1;
  time_t epoch = mktime(&t);
  struct timeval tv = { epoch, 0 };
  settimeofday(&tv, NULL);
}

String getTimestamp() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) return "Time error";
  char buffer[30];
  strftime(buffer, sizeof(buffer), "%d-%m-%Y %H:%M:%S", &timeinfo);
  return String(buffer);
}

// ================================================================
//   STAGNATION TIMER
// ================================================================
void startStagnantTimer() {
  if (!stagnantTimerRunning) {
    stagnantSince        = millis();
    stagnantTimerRunning = true;
    Serial.println("[TIMER] Started");
  }
}

void resetStagnantTimer() {
  if (stagnantTimerRunning) Serial.println("[TIMER] RESET");
  stagnantSince        = 0;
  stagnantTimerRunning = false;
  buzzerActive         = false;
  digitalWrite(BUZZER_PIN, LOW);
}

unsigned long getStagnantDuration() {
  if (!stagnantTimerRunning) return 0;
  return millis() - stagnantSince;
}

bool isStagnantAlertDue() {
  return stagnantTimerRunning && (getStagnantDuration() >= STAGNANT_ALERT_MS);
}

// ================================================================
//   BUZZER
// ================================================================
void beep(int duration) {
  digitalWrite(BUZZER_PIN, HIGH); delay(duration);
  digitalWrite(BUZZER_PIN, LOW);  delay(BUZZ_PAUSE);
}

void buzzCritical() {
  for (int i = 0; i < 5; i++) {
    digitalWrite(BUZZER_PIN, HIGH); delay(100);
    digitalWrite(BUZZER_PIN, LOW);  delay(100);
  }
}

void buzzHigh()     { beep(BUZZ_LONG);  beep(BUZZ_SHORT); beep(BUZZ_LONG); }
void buzzModerate() { beep(BUZZ_SHORT); beep(BUZZ_SHORT); }

// ================================================================
//   VIBRATION CHECK — Count Based
// ================================================================
bool checkVibration() {
  Serial.println("[VIB] Sampling 10s...");
  int count = 0;
  unsigned long startTime = millis();

  while (millis() - startTime < VIBRATION_WINDOW_MS) {
    if (digitalRead(VIBRATION_PIN) == HIGH) {
      count++;
      delay(50);
    }
  }

  Serial.print("[VIB] Count: "); Serial.println(count);

  if (count == 0) {
    Serial.println("[VIB] Stagnant water");
    return false;

  } else if (count < 50) {
    Serial.println("[VIB] Possible water movement");
    return true;

  } else {
    Serial.println("[VIB] Continuous vibration (likely wind) — ignored");
    return false;
  }
}

// ================================================================
//   WATER SENSOR
// ================================================================
String getWaterStatus(int val) {
  if (val <= WATER_THRESHOLD) return "DRY";
  int readings[STAGNANT_READINGS];
  readings[0] = val;
  for (int i = 1; i < STAGNANT_READINGS; i++) {
    delay(STAGNANT_DELAY_MS);
    readings[i] = analogRead(WATER_PIN);
  }
  int minVal = readings[0], maxVal = readings[0];
  for (int i = 1; i < STAGNANT_READINGS; i++) {
    if (readings[i] < minVal) minVal = readings[i];
    if (readings[i] > maxVal) maxVal = readings[i];
  }
  return ((maxVal - minVal) < STAGNANT_VARIANCE) ? "STAGNANT" : "FLOWING";
}

// ================================================================
//   TURBIDITY
// ================================================================
int readTurbidity() {
  long sum = 0;
  for (int i = 0; i < 10; i++) { sum += analogRead(TURBIDITY_PIN); delay(10); }
  return sum / 10;
}

String getTurbidityStatus(int val) {
  if (val > TURBIDITY_HIGH) return "HIGH";
  if (val > TURBIDITY_MID)  return "MEDIUM";
  return "CLEAR";
}

// ================================================================
//   LDR
// ================================================================
int readLDR() {
  long sum = 0;
  for (int i = 0; i < 5; i++) { sum += analogRead(LDR_PIN); delay(20); }
  return sum / 5;
}

// ================================================================
//   MAIN SENSOR READ + BLYNK SEND
// ================================================================
void readAndSend() {
  Serial.println("\n================================================");
  Serial.print("Time         : "); Serial.println(getTimestamp());

  // -------- WATER --------
  int waterValue    = analogRead(WATER_PIN);
  String waterStatus = getWaterStatus(waterValue);
  Serial.print("Water Raw    : "); Serial.println(waterValue);
  Serial.print("Water Status : "); Serial.println(waterStatus);

  if (waterStatus == "DRY") {
    waterDetected = false; isStagnant = false;
    resetStagnantTimer();
  } else if (waterStatus == "STAGNANT") {
    waterDetected = true; isStagnant = true;
  } else {
    waterDetected = true; isStagnant = false;
  }
  Blynk.virtualWrite(V0, waterStatus);     // V0 — Water Status

  // -------- TURBIDITY --------
  int turbValue     = readTurbidity();
  String turbStatus = getTurbidityStatus(turbValue);
  turbidityRisky    = (turbStatus == "HIGH" || turbStatus == "MEDIUM");
  Serial.print("Turbidity    : "); Serial.print(turbValue);
  Serial.print("  ->  "); Serial.println(turbStatus);
  Blynk.virtualWrite(V1, turbStatus);      // V1 — Turbidity

  // -------- VIBRATION --------
  if (waterDetected) {
    bool disturbance = checkVibration();
    if (disturbance) {
      resetStagnantTimer();
      Blynk.virtualWrite(V2, "MOVEMENT");  // V2 — Vibration
      Serial.println("Vibration    : MOVEMENT — timer reset");
    } else {
      startStagnantTimer();
      Blynk.virtualWrite(V2, "STAGNANT");  // V2 — Vibration
      unsigned long elapsed   = getStagnantDuration();
      unsigned long remaining = 0;
      if (elapsed < STAGNANT_ALERT_MS) remaining = (STAGNANT_ALERT_MS - elapsed) / 1000;
      Serial.print("Vibration    : SILENT — ");
      Serial.print(elapsed / 1000); Serial.print("s | alert in ");
      Serial.print(remaining); Serial.println("s");
    }
  } else {
    Blynk.virtualWrite(V2, "NO WATER");    // V2 — Vibration
    Serial.println("Vibration    : Skipped");
  }

  // -------- LDR (local only — not sent to Blynk) --------
  int ldrValue  = readLDR();
  ldrFavourable = (ldrValue >= LDR_FAVOURABLE_MIN);
  Serial.print("LDR          : "); Serial.println(ldrValue);

  // -------- DHT11 --------
  float humidity    = dht.readHumidity();
  float temperature = dht.readTemperature();

  if (isnan(humidity) || isnan(temperature)) {
    Serial.println("DHT11        : ERROR");
    tempFavourable = false; humidFavourable = false;
  } else {
    Serial.print("Temperature  : "); Serial.print(temperature); Serial.println(" C");
    Serial.print("Humidity     : "); Serial.print(humidity);    Serial.println(" %");
    tempFavourable  = (temperature >= TEMP_MIN && temperature <= TEMP_MAX);
    humidFavourable = (humidity    >= HUM_MIN  && humidity    <= HUM_MAX);
    Blynk.virtualWrite(V3, temperature);   // V3 — Temperature
    Blynk.virtualWrite(V4, humidity);      // V4 — Humidity
  }

  // -------- RISK ASSESSMENT (local only — not sent to Blynk) --------
  bool heatConfirmed = tempFavourable && ldrFavourable;
  bool heatPartial   = tempFavourable || ldrFavourable;

  Serial.println("................................");

  if (isStagnantAlertDue()) {
    if (turbidityRisky && heatConfirmed && humidFavourable) {
      Serial.println("!! CRITICAL: Stagnant + Turbid + Warm + Humid");
      buzzCritical();
      Blynk.logEvent("mosquito_alert", "CRITICAL: Drain water IMMEDIATELY!");

    } else if (heatConfirmed && humidFavourable) {
      Serial.println("!! HIGH: Stagnant 2min + All conditions met");
      buzzHigh();
      Blynk.logEvent("mosquito_alert", "HIGH: Drain standing water NOW");

    } else if (heatPartial) {
      Serial.println("!! WARNING: Stagnant + Partial conditions");
      buzzModerate();
      Blynk.logEvent("mosquito_alert", "WARNING: Drain water as precaution");

    } else {
      Serial.println(">> MODERATE: Stagnant 2min");
      beep(BUZZ_SHORT);
    }

  } else if (waterDetected && heatConfirmed && humidFavourable) {
    Serial.println(">> CAUTION: Conditions met — monitoring");

  } else if (waterDetected) {
    Serial.println("-- Water detected — monitoring");

  } else {
    Serial.println("OK SAFE: No water");
  }

  Serial.println("================================================");
}

// ================================================================
//   SETUP
// ================================================================
void setup() {
  Serial.begin(115200);
  dht.begin();
  delay(2000);
  pinMode(VIBRATION_PIN, INPUT);
  pinMode(WATER_PIN, INPUT_PULLDOWN);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  setInternalRTC();

  Serial.println("Connecting to WiFi + Blynk...");
  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, pass);
  Serial.println("Blynk Connected!");

  beep(100); beep(100);

  Serial.println("================================================");
  Serial.println("   LUMINA — Mosquito Breeding Alert System");
  Serial.println("================================================");
  Serial.print("  Started : "); Serial.println(getTimestamp());
  Serial.println("================================================");

  timer.setInterval(15000L, readAndSend);
}

// ================================================================
//   LOOP
// ================================================================
void loop() {
  Blynk.run();
  timer.run();
}