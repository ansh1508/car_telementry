// Car telemetry: ESP32 + MPU6050 + GPS -> live dashboard.
//
// WiFi mode: on power-up the ESP32 creates its own WiFi network and serves the
// dashboard itself at http://192.168.4.1 (no laptop server, no internet needed).
// USB mode: run start_usb_dashboard.bat on the laptop; the same dashboard opens
// there, fed over the USB cable. Both work at once when WiFi is enabled.
//
// Board: "ESP32 Dev Module". Libraries: TinyGPSPlus (MPU6050 is read directly).

#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <TinyGPSPlus.h>
#include <SD.h>
#include "esp_system.h"
#include "esp_log.h"
#include "dashboard.h"

// ---------------- Settings ----------------
// This board resets the moment WiFi starts (its power supply can't deliver the
// surge), so WiFi is off and the dashboard runs over USB instead. Set to true
// once the cable/board is replaced and WiFi starts without a brownout.
const bool WIFI_ENABLED = false;

const char *AP_SSID = "CarTelemetry";
const char *AP_PASS = "car12345";  // WiFi password, at least 8 characters

// Lower transmit power = smaller current spikes, which keeps a weak power
// supply from resetting the board. Range is still ~15-20 m. Raise to
// WIFI_POWER_15dBm or WIFI_POWER_19_5dBm once the power supply is solid.
const wifi_power_t WIFI_TX_POWER = WIFI_POWER_8_5dBm;

const int GPS_RX_PIN = 16;  // ESP32 pin wired to GPS TX
const int GPS_TX_PIN = 17;  // ESP32 pin wired to GPS RX
const uint32_t GPS_BAUD = 9600;
const int I2C_SDA = 21;
const int I2C_SCL = 22;
const int SD_CS = 5;  // microSD on the default SPI pins: SCK 18, MISO 19, MOSI 23

const uint32_t SAMPLE_HZ = 100;  // MPU6050 samples per second
const uint32_t BUF_LEN = 512;    // samples kept for the dashboard (~5 s)
const uint32_t MAX_SEND = 250;   // samples per /data response

// MPU6050 ranges: +-4 g and +-500 deg/s
const float ACCEL_SCALE = 9.80665f / 8192.0f;  // m/s^2 per LSB
const float GYRO_SCALE = 1.0f / 65.5f;         // deg/s per LSB

// ---------------- State ----------------
WebServer server(80);
TinyGPSPlus gps;
TinyGPSCustom satsInView(gps, "GPGSV", 3);

struct Sample {
  uint32_t ms;
  int16_t v[6];  // ax ay az gx gy gz (raw)
};
static Sample ring[BUF_LEN];
static volatile uint32_t sampleCount = 0;  // total samples taken = next seq
static portMUX_TYPE ringMux = portMUX_INITIALIZER_UNLOCKED;

static uint8_t mpuAddr = 0;  // 0 = not found
static uint8_t mpuWhoAmI = 0;
static volatile bool mpuOk = false;
static volatile uint32_t mpuErrors = 0;

static uint32_t bootId;
RTC_NOINIT_ATTR uint32_t resetsSincePowerOn;  // survives software resets
static const char *resetReason = "unknown";

static bool sdOk = false;
static uint32_t sdMB = 0;
static const char *sdMsg = "not checked";

// Boot self-test: mount the card, write a file, read it back, delete it.
static void sdSelfTest() {
  if (!SD.begin(SD_CS)) { sdMsg = "no card or wiring problem"; return; }
  if (SD.cardType() == CARD_NONE) { sdMsg = "no card inserted"; return; }
  sdMB = SD.cardSize() / (1024 * 1024);
  File f = SD.open("/selftest.txt", FILE_WRITE);
  bool wrote = f && f.print("car-telemetry") == 13;
  if (f) f.close();
  f = SD.open("/selftest.txt");
  bool read = f && f.readString() == "car-telemetry";
  if (f) f.close();
  SD.remove("/selftest.txt");
  sdOk = wrote && read;
  sdMsg = sdOk ? "ok" : (wrote ? "read-back failed" : "write failed");
}

// ---------------- MPU6050 ----------------
static bool mpuWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool mpuInit() {
  const uint8_t candidates[] = {0x68, 0x69};
  mpuAddr = 0;
  for (uint8_t a : candidates) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) { mpuAddr = a; break; }
  }
  if (!mpuAddr) return false;

  Wire.beginTransmission(mpuAddr);
  Wire.write(0x75);  // WHO_AM_I (clones report other values; any answer is fine)
  if (Wire.endTransmission(false) == 0 && Wire.requestFrom(mpuAddr, (uint8_t)1) == 1) mpuWhoAmI = Wire.read();

  return mpuWrite(0x6B, 0x01)    // wake up, gyro clock
         && mpuWrite(0x19, 0x00) // sample rate divider: 1 kHz internal
         && mpuWrite(0x1A, 0x03) // low-pass ~44 Hz, suits 100 Hz sampling
         && mpuWrite(0x1B, 0x08) // gyro +-500 deg/s
         && mpuWrite(0x1C, 0x08);// accel +-4 g
}

static bool mpuRead(int16_t out[6]) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(mpuAddr, (uint8_t)14) != 14) return false;
  uint8_t b[14];
  for (int i = 0; i < 14; i++) b[i] = Wire.read();
  out[0] = (b[0] << 8) | b[1];    // ax
  out[1] = (b[2] << 8) | b[3];    // ay
  out[2] = (b[4] << 8) | b[5];    // az
  out[3] = (b[8] << 8) | b[9];    // gx  (b[6..7] is temperature)
  out[4] = (b[10] << 8) | b[11];  // gy
  out[5] = (b[12] << 8) | b[13];  // gz
  // A loose wire or a just-reset sensor reads back the same junk on every axis.
  if (out[0] == out[1] && out[1] == out[2]) return false;
  return true;
}

// Reads the MPU6050 at a fixed rate, independent of WiFi traffic in loop().
static void samplerTask(void *) {
  TickType_t last = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(1000 / SAMPLE_HZ);
  uint32_t failStreak = 0, lastRetry = 0;
  for (;;) {
    vTaskDelayUntil(&last, period);
    if (!mpuOk) {
      if (millis() - lastRetry > 2000) { lastRetry = millis(); mpuOk = mpuInit(); }
      continue;
    }
    int16_t v[6];
    if (!mpuRead(v)) {
      mpuErrors = mpuErrors + 1;
      if (++failStreak >= 50) { mpuOk = false; failStreak = 0; }  // loose wire: re-detect
      continue;
    }
    failStreak = 0;
    portENTER_CRITICAL(&ringMux);
    Sample &s = ring[sampleCount % BUF_LEN];
    s.ms = millis();
    memcpy(s.v, v, sizeof(v));
    sampleCount = sampleCount + 1;
    portEXIT_CRITICAL(&ringMux);
  }
}

// ---------------- Web ----------------
static void handleRoot() {
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/html", DASHBOARD_HTML);
}

// Status fields shared by /data (WiFi) and the "J," line (USB), without braces.
static int writeStatus(char *out, size_t size) {
  bool fix = gps.location.isValid() && gps.location.age() < 3000;
  char lat[16] = "null", lon[16] = "null", spd[12] = "null", alt[12] = "null", hdop[10] = "null", utc[12] = "null";
  if (fix) {
    snprintf(lat, sizeof lat, "%.6f", gps.location.lat());
    snprintf(lon, sizeof lon, "%.6f", gps.location.lng());
  }
  if (gps.speed.isValid() && gps.speed.age() < 3000) snprintf(spd, sizeof spd, "%.2f", gps.speed.kmph());
  if (gps.altitude.isValid() && gps.altitude.age() < 3000) snprintf(alt, sizeof alt, "%.1f", gps.altitude.meters());
  if (gps.hdop.isValid()) snprintf(hdop, sizeof hdop, "%.2f", gps.hdop.hdop());
  if (gps.time.isValid())
    snprintf(utc, sizeof utc, "\"%02d:%02d:%02d\"", gps.time.hour(), gps.time.minute(), gps.time.second());

  return snprintf(out, size,
    "\"boot\":%lu,\"up\":%lu,\"rst\":\"%s\",\"resets\":%lu,\"heap\":%lu,\"wifi\":%s,\"clients\":%d,"
    "\"hz\":%lu,\"mpu\":%s,\"mpuAddr\":%u,\"whoami\":%u,\"mpuErr\":%lu,\"as\":%.8f,\"gs\":%.8f,"
    "\"gps\":{\"chars\":%lu,\"good\":%lu,\"bad\":%lu,\"fix\":%s,\"lat\":%s,\"lon\":%s,\"kmph\":%s,\"alt\":%s,"
    "\"sats\":%lu,\"inView\":%d,\"hdop\":%s,\"utc\":%s},\"sd\":{\"ok\":%s,\"mb\":%lu,\"msg\":\"%s\"}",
    (unsigned long)bootId, (unsigned long)millis(), resetReason, (unsigned long)resetsSincePowerOn,
    (unsigned long)ESP.getFreeHeap(), WIFI_ENABLED ? "true" : "false",
    WIFI_ENABLED ? WiFi.softAPgetStationNum() : 0,
    (unsigned long)SAMPLE_HZ, mpuOk ? "true" : "false", mpuAddr, mpuWhoAmI, (unsigned long)mpuErrors,
    ACCEL_SCALE, GYRO_SCALE,
    (unsigned long)gps.charsProcessed(), (unsigned long)gps.passedChecksum(), (unsigned long)gps.failedChecksum(),
    fix ? "true" : "false",
    lat, lon, spd, alt, (unsigned long)gps.satellites.value(), atoi(satsInView.value()), hdop, utc,
    sdOk ? "true" : "false", (unsigned long)sdMB, sdMsg);
}

// GET /data?since=N  ->  status + every sample after seq N (or the last second).
static void handleData() {
  static Sample batch[MAX_SEND];
  static char out[MAX_SEND * 56 + 1024];

  long since = server.hasArg("since") ? server.arg("since").toInt() : -1;

  portENTER_CRITICAL(&ringMux);
  uint32_t count = sampleCount;
  uint32_t oldest = count > BUF_LEN ? count - BUF_LEN : 0;
  uint32_t first = since < 0 ? (count > SAMPLE_HZ ? count - SAMPLE_HZ : 0) : (uint32_t)since + 1;
  if (first > count) first = count > SAMPLE_HZ ? count - SAMPLE_HZ : 0;  // client ahead: ESP restarted
  bool gap = since >= 0 && first < oldest;
  if (first < oldest) first = oldest;
  uint32_t n = count - first;
  if (n > MAX_SEND) n = MAX_SEND;
  for (uint32_t i = 0; i < n; i++) batch[i] = ring[(first + i) % BUF_LEN];
  portEXIT_CRITICAL(&ringMux);

  int len = snprintf(out, sizeof out, "{");
  len += writeStatus(out + len, sizeof out - len);
  len += snprintf(out + len, sizeof out - len, ",\"gap\":%s,\"s0\":%lu,\"s\":[", gap ? "true" : "false",
                  (unsigned long)first);

  for (uint32_t i = 0; i < n; i++) {
    const Sample &s = batch[i];
    len += snprintf(out + len, sizeof out - len, "%s[%lu,%d,%d,%d,%d,%d,%d]", i ? "," : "",
                    (unsigned long)s.ms, s.v[0], s.v[1], s.v[2], s.v[3], s.v[4], s.v[5]);
  }
  len += snprintf(out + len, sizeof out - len, "]}");

  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "application/json", out, len);
}

// ---------------- USB ----------------
// While usb_bridge.py keeps sending "S" (once a second), stream every sample as
// "D,seq,ms,ax,ay,az,gx,gy,gz" and the status once a second as "J,{...}".
// Without it the Serial Monitor only shows the 1 s status line.
static void serviceUsbStream() {
  static uint32_t lastKeepalive = 0, nextSeq = 0, lastStatus = 0;
  static bool streaming = false;
  while (Serial.available()) {
    if (Serial.read() != 'S') continue;
    if (!streaming) {
      streaming = true;
      nextSeq = sampleCount > SAMPLE_HZ ? sampleCount - SAMPLE_HZ : 0;
      lastStatus = 0;
    }
    lastKeepalive = millis();
  }
  if (streaming && millis() - lastKeepalive > 3000) streaming = false;
  if (!streaming) return;

  static Sample chunk[32];
  for (;;) {
    portENTER_CRITICAL(&ringMux);
    uint32_t count = sampleCount;
    if (count - nextSeq > BUF_LEN) nextSeq = count - BUF_LEN;  // fell behind: skip ahead
    uint32_t n = count - nextSeq;
    if (n > 32) n = 32;
    for (uint32_t i = 0; i < n; i++) chunk[i] = ring[(nextSeq + i) % BUF_LEN];
    portEXIT_CRITICAL(&ringMux);
    if (!n) break;
    for (uint32_t i = 0; i < n; i++) {
      const Sample &s = chunk[i];
      Serial.printf("D,%lu,%lu,%d,%d,%d,%d,%d,%d\n", (unsigned long)(nextSeq + i), (unsigned long)s.ms,
                    s.v[0], s.v[1], s.v[2], s.v[3], s.v[4], s.v[5]);
    }
    nextSeq += n;
  }

  if (lastStatus == 0 || millis() - lastStatus >= 1000) {
    lastStatus = millis();
    static char line[768];
    int len = snprintf(line, sizeof line, "J,{");
    len += writeStatus(line + len, sizeof line - len);
    snprintf(line + len, sizeof line - len, "}\n");
    Serial.print(line);
  }
}

// ---------------- Setup / loop ----------------
static const char *describeReset(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_SW: return "software";
    case ESP_RST_EXT: return "reset-button";
    case ESP_RST_DEEPSLEEP: return "deep-sleep";
    default: return "unknown";
  }
}

void setup() {
  Serial.setTxBufferSize(4096);  // USB streaming must not stall the loop
  Serial.begin(115200);
  // A loose MPU wire makes the I2C driver log 4 lines per failed read (400/s), which
  // floods the USB link. The dashboard already reports "MPU6050 not responding".
  esp_log_level_set("i2c.master", ESP_LOG_NONE);
  esp_log_level_set("i2c", ESP_LOG_NONE);
  esp_reset_reason_t r = esp_reset_reason();
  resetReason = describeReset(r);
  if (r == ESP_RST_POWERON || resetsSincePowerOn > 100000) resetsSincePowerOn = 0;
  else resetsSincePowerOn++;
  bootId = esp_random() & 0x7fffffff;

  Serial.printf("\n\n=== Car telemetry booting (reset reason: %s, resets since power-on: %lu) ===\n",
                resetReason, (unsigned long)resetsSincePowerOn);
  if (r == ESP_RST_BROWNOUT)
    Serial.println("!!! BROWNOUT: the supply voltage dipped. Use a better USB cable/port or power bank,"
                   " and power the GPS from 5V (VIN) instead of 3V3.");

  // Sensors first, WiFi last: WiFi start-up draws the biggest current spike.
  Serial2.setRxBufferSize(1024);
  Serial2.begin(GPS_BAUD, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);

  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(400000);
  mpuOk = mpuInit();
  if (mpuOk) Serial.printf("MPU6050 OK at 0x%02X (WHO_AM_I 0x%02X)\n", mpuAddr, mpuWhoAmI);
  else Serial.println("MPU6050 NOT found - check SDA=21, SCL=22, VCC, GND. Will keep retrying.");
  xTaskCreatePinnedToCore(samplerTask, "sampler", 4096, nullptr, 2, nullptr, 1);

  sdSelfTest();
  if (sdOk) Serial.printf("SD card OK: %lu MB, write/read test passed\n", (unsigned long)sdMB);
  else Serial.printf("SD card FAILED: %s - check CS=5, SCK=18, MISO=19, MOSI=23, VCC=VIN(5V), FAT32\n", sdMsg);

  if (!WIFI_ENABLED) {
    Serial.println("WiFi is OFF (WIFI_ENABLED = false). Run start_usb_dashboard.bat on the laptop.");
    return;
  }
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, 6, 0, 4);
  WiFi.setTxPower(WIFI_TX_POWER);
  Serial.printf("WiFi network \"%s\" (password \"%s\") -> open http://%s\n", AP_SSID, AP_PASS,
                WiFi.softAPIP().toString().c_str());

  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.onNotFound([] { server.send(404, "text/plain", "Not found. Open / for the dashboard."); });
  server.begin();
}

void loop() {
  while (Serial2.available()) gps.encode(Serial2.read());
  if (WIFI_ENABLED) server.handleClient();
  serviceUsbStream();

  // One status line per second over USB, for checking without WiFi.
  static uint32_t lastPrint = 0;
  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();
    float amag = NAN;
    uint32_t count;
    portENTER_CRITICAL(&ringMux);
    count = sampleCount;
    if (count) {
      const Sample &s = ring[(count - 1) % BUF_LEN];
      amag = sqrtf((float)s.v[0] * s.v[0] + (float)s.v[1] * s.v[1] + (float)s.v[2] * s.v[2]) * ACCEL_SCALE;
    }
    portEXIT_CRITICAL(&ringMux);
    Serial.printf("t=%lus samples=%lu mpu=%s |a|=%.2f m/s2 gps_chars=%lu fix=%s sats=%lu in_view=%s clients=%d\n",
                  (unsigned long)(millis() / 1000), (unsigned long)count, mpuOk ? "ok" : "MISSING", amag,
                  (unsigned long)gps.charsProcessed(), gps.location.isValid() ? "yes" : "no",
                  (unsigned long)gps.satellites.value(), satsInView.isValid() ? satsInView.value() : "?",
                  WIFI_ENABLED ? WiFi.softAPgetStationNum() : 0);
  }
  delay(1);
}
