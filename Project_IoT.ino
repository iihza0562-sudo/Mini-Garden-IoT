#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>

// =====================================
// 1. KONFIGURASI WIFI
// =====================================

#define WIFI_SSID "NAMA_WIFI"
#define WIFI_PASSWORD "PASSWORD_WIFI"

// =====================================
// 2. KONFIGURASI FIREBASE
// =====================================

#define DATABASE_URL "https://smart-garden-dce4c-default-rtdb.firebaseio.com"

// =====================================
// 3. KONFIGURASI PIN
// =====================================

#define SOIL_PIN 34
#define DHT_PIN 4
#define DHT_TYPE DHT22
#define RELAY_PIN 26

#define LCD_SDA 21
#define LCD_SCL 22

// =====================================
// 4. KONFIGURASI RELAY
// =====================================

const bool RELAY_ACTIVE_LOW = false;

// =====================================
// 5. KALIBRASI SENSOR TANAH
// =====================================

const int SOIL_DRY = 3000;
const int SOIL_WET = 1300;

// =====================================
// 6. BATAS KELEMBAPAN TANAH
// =====================================

const int PUMP_ON_LIMIT = 35;
const int PUMP_OFF_LIMIT = 60;

// =====================================
// 7. OBJEK SENSOR DAN LCD
// =====================================

DHT dht(DHT_PIN, DHT_TYPE);

LiquidCrystal_I2C lcd(0x27, 16, 2);

WiFiClientSecure secureClient;

// =====================================
// 8. VARIABEL SISTEM
// =====================================

float temperature = NAN;
float airHumidity = NAN;

int soilRaw = 0;
int soilPercent = 0;

bool pumpState = false;

unsigned long lastDHTRead = 0;
unsigned long lastLCDUpdate = 0;
unsigned long lastSerialUpdate = 0;
unsigned long lastFirebaseUpdate = 0;
unsigned long lastWiFiCheck = 0;

const unsigned long DHT_INTERVAL = 2500;
const unsigned long LCD_INTERVAL = 1000;
const unsigned long SERIAL_INTERVAL = 2000;
const unsigned long FIREBASE_INTERVAL = 5000;
const unsigned long WIFI_INTERVAL = 10000;

// =====================================
// 9. FUNGSI RELAY
// =====================================

void setPump(bool state) {

  pumpState = state;

  if (RELAY_ACTIVE_LOW) {
    digitalWrite(RELAY_PIN, state ? LOW : HIGH);
  } else {
    digitalWrite(RELAY_PIN, state ? HIGH : LOW);
  }
}

// =====================================
// 10. BACA SENSOR TANAH
// =====================================

int readSoilSensor() {

  long total = 0;

  for (int i = 0; i < 10; i++) {
    total += analogRead(SOIL_PIN);
    delay(10);
  }

  return total / 10;
}

// =====================================
// 11. KONVERSI KE PERSENTASE
// =====================================

int calculateSoilPercent(int rawValue) {

  float percent =
    ((float)(SOIL_DRY - rawValue) /
    (float)(SOIL_DRY - SOIL_WET)) * 100.0;

  percent = constrain(percent, 0, 100);

  return round(percent);
}

// =====================================
// 12. BACA SENSOR DHT22
// =====================================

void readDHTSensor() {

  unsigned long now = millis();

  if (now - lastDHTRead < DHT_INTERVAL) {
    return;
  }

  lastDHTRead = now;

  float newHumidity = dht.readHumidity();
  float newTemperature = dht.readTemperature();

  if (isnan(newHumidity) || isnan(newTemperature)) {

    Serial.println("PERINGATAN: DHT22 gagal dibaca!");

    return;
  }

  airHumidity = newHumidity;
  temperature = newTemperature;

  Serial.println("DHT22 berhasil dibaca.");
}

// =====================================
// 13. KONTROL POMPA OTOMATIS
// =====================================

void controlPump() {

  if (soilPercent <= PUMP_ON_LIMIT) {

    setPump(true);

  } else if (soilPercent >= PUMP_OFF_LIMIT) {

    setPump(false);
  }
}

// =====================================
// 14. KONEKSI WIFI
// =====================================

void connectWiFi() {

  WiFi.mode(WIFI_STA);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Menghubungkan WiFi");

  unsigned long startAttempt = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - startAttempt < 20000) {

    Serial.print(".");
    delay(500);
  }

  if (WiFi.status() == WL_CONNECTED) {

    Serial.println("\nWiFi berhasil terhubung!");

    Serial.print("IP ESP32: ");
    Serial.println(WiFi.localIP());

  } else {

    Serial.println("\nWiFi gagal terhubung.");
  }
}

// =====================================
// 15. KIRIM DATA KE FIREBASE
// =====================================

void sendFirebaseData() {

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("Firebase: WiFi terputus.");

    return;
  }

  if (isnan(temperature) || isnan(airHumidity)) {

    Serial.println("Firebase: menunggu data DHT22 valid.");

    return;
  }

  HTTPClient http;

  String url = String(DATABASE_URL) +
               "/smartgarden/latest.json";

  // Membuat koneksi HTTPS
  secureClient.setInsecure();

  if (!http.begin(secureClient, url)) {

    Serial.println("Gagal memulai koneksi Firebase.");

    return;
  }

  http.addHeader("Content-Type", "application/json");

  // Membuat JSON
  String jsonData = "{";

  jsonData += "\"soilRaw\":" + String(soilRaw) + ",";
  jsonData += "\"soilPercent\":" + String(soilPercent) + ",";
  jsonData += "\"temperature\":" + String(temperature, 1) + ",";
  jsonData += "\"airHumidity\":" + String(airHumidity, 1) + ",";
  jsonData += "\"pumpState\":";
  jsonData += pumpState ? "true" : "false";

  jsonData += "}";

  Serial.println("========================");
  Serial.println("Mengirim data Firebase:");
  Serial.println(jsonData);

  // Mengirim data menggunakan HTTP PUT
  int httpCode = http.PUT(jsonData);

  if (httpCode > 0) {

    Serial.print("HTTP Response: ");
    Serial.println(httpCode);

    if (httpCode == HTTP_CODE_OK) {

      Serial.println("BERHASIL: Data masuk Firebase!");

    } else {

      Serial.println("GAGAL: Periksa Firebase Rules.");

      Serial.println(http.getString());
    }

  } else {

    Serial.print("Koneksi gagal: ");
    Serial.println(http.errorToString(httpCode));
  }

  http.end();

  Serial.println("========================");
}

// =====================================
// 16. UPDATE LCD
// =====================================

void updateLCD() {

  unsigned long now = millis();

  if (now - lastLCDUpdate < LCD_INTERVAL) {
    return;
  }

  lastLCDUpdate = now;

  lcd.clear();

  lcd.setCursor(0, 0);

  lcd.print("Tanah:");
  lcd.print(soilPercent);
  lcd.print("% ");

  lcd.print(pumpState ? "P:ON" : "P:OFF");

  lcd.setCursor(0, 1);

  lcd.print("S:");

  if (isnan(temperature)) {
    lcd.print("--");
  } else {
    lcd.print(temperature, 1);
  }

  lcd.print("C U:");

  if (isnan(airHumidity)) {
    lcd.print("--");
  } else {
    lcd.print(airHumidity, 0);
  }

  lcd.print("%");
}

// =====================================
// 17. SERIAL MONITOR
// =====================================

void updateSerial() {

  unsigned long now = millis();

  if (now - lastSerialUpdate < SERIAL_INTERVAL) {
    return;
  }

  lastSerialUpdate = now;

  Serial.println("========================");

  Serial.print("Tanah mentah: ");
  Serial.println(soilRaw);

  Serial.print("Kelembapan tanah: ");
  Serial.print(soilPercent);
  Serial.println("%");

  Serial.print("Suhu udara: ");

  if (isnan(temperature)) {
    Serial.println("Gagal dibaca");
  } else {
    Serial.print(temperature);
    Serial.println(" C");
  }

  Serial.print("Kelembapan udara: ");

  if (isnan(airHumidity)) {
    Serial.println("Gagal dibaca");
  } else {
    Serial.print(airHumidity);
    Serial.println("%");
  }

  Serial.print("Status pompa: ");
  Serial.println(pumpState ? "MENYALA" : "MATI");

  Serial.print("Status WiFi: ");
  Serial.println(
    WiFi.status() == WL_CONNECTED ?
    "TERHUBUNG" : "TERPUTUS"
  );

  Serial.println("========================");
}

// =====================================
// 18. SETUP
// =====================================

void setup() {

  Serial.begin(115200);

  // Konfigurasi ADC
  analogReadResolution(12);
  analogSetPinAttenuation(SOIL_PIN, ADC_11db);

  // Konfigurasi relay
  pinMode(RELAY_PIN, OUTPUT);
  setPump(false);

  // Inisialisasi I2C
  Wire.begin(LCD_SDA, LCD_SCL);

  // Inisialisasi LCD
  lcd.init();
  lcd.backlight();

  lcd.setCursor(0, 0);
  lcd.print("Smart Garden");

  lcd.setCursor(0, 1);
  lcd.print("Memulai...");

  // Inisialisasi DHT22
  dht.begin();

  delay(2000);

  lcd.clear();

  Serial.println("SISTEM MONITORING DIMULAI");

  // Koneksi WiFi
  connectWiFi();

  Serial.println("Sistem siap digunakan.");
}

// =====================================
// 19. LOOP UTAMA
// =====================================

void loop() {

  // 1. Baca sensor tanah
  soilRaw = readSoilSensor();

  // 2. Hitung kelembapan tanah
  soilPercent = calculateSoilPercent(soilRaw);

  // 3. Baca DHT22
  readDHTSensor();

  // 4. Kontrol pompa
  controlPump();

  // 5. Update LCD
  updateLCD();

  // 6. Update Serial Monitor
  updateSerial();

  unsigned long now = millis();

  // 7. Kirim data ke Firebase setiap 5 detik
  if (now - lastFirebaseUpdate >= FIREBASE_INTERVAL) {

    lastFirebaseUpdate = now;

    sendFirebaseData();
  }

  // 8. Periksa koneksi WiFi setiap 10 detik
  if (now - lastWiFiCheck >= WIFI_INTERVAL) {

    lastWiFiCheck = now;

    if (WiFi.status() != WL_CONNECTED) {

      Serial.println("WiFi terputus, mencoba menyambungkan ulang...");

      WiFi.reconnect();
    }
  }
}