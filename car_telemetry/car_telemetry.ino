// WrenchWise: ESP32 + MPU6050 + GPS + DS18B20 temperature probe -> live dashboard.
//
// WiFi mode: on power-up the ESP32 creates its own WiFi network and serves the
// dashboard itself at http://192.168.4.1 (no laptop server, no internet needed).
// USB mode: run start_usb_dashboard.bat on the laptop; the same dashboard opens
// there, fed over the USB cable. Both work at once when WiFi is enabled.
// microSD: from power-on, every sample (100 Hz) plus the GPS position is written to
// a new /log_NNN.csv on the card, with or without the laptop. Flushed every second,
// so cutting the power loses at most the last second.
//
// Alarms and the health score are worked out here, so the buzzer, the dashboard and the Android
// app all react to the same events, and the buzzer works with no phone or laptop around.
//
// Board: "ESP32 Dev Module". Libraries: TinyGPSPlus, OneWire (MPU6050 and DS18B20 are read directly).

#include <OneWire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Wire.h>
#include <SD.h>
#include <TinyGPSPlus.h>
#include <Preferences.h>
#include "esp_system.h"
#include "esp_log.h"
#include "dashboard.h"
#include "health.h"

// ---------------- Settings ----------------
// false = no WiFi; the dashboard then runs over USB (start_usb_dashboard.bat).
const bool WIFI_ENABLED = true;

// The ESP32's own network. Always on, so the dashboard works even without a hotspot.
const char *AP_SSID = "CarTelemetry";
const char *AP_PASS = "car12345";  // WiFi password, at least 8 characters

// Your phone's hotspot. When it's on, the ESP32 joins it too, so the phone keeps
// mobile data and the satellite map loads. The name and password live in secrets.h,
// which git ignores: copy secrets.example.h to secrets.h and fill it in. Without it, this is skipped.
#if __has_include("secrets.h")
#include "secrets.h"
#else
const char *HOTSPOT_SSID = "";
const char *HOTSPOT_PASS = "";
#endif
const char *HOSTNAME = "cartelemetry";  // dashboard also at http://cartelemetry.local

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
const int TEMP_PIN = 4;  // DS18B20 data (yellow), 4.7k pull-up to 3V3

const int BUZZER_PIN = 27;  // 2-leg buzzer: + leg through 100 ohm here, - leg to GND
// Car on/off: the ESP32 sits between the RC receiver's throttle channel and the ESC.
const int THROTTLE_IN_PIN = 25;   // receiver throttle signal (3.3 V; a 5 V receiver needs a divider: 10k to this pin, 20k from it to GND)
const int THROTTLE_OUT_PIN = 26;  // ESC signal wire
const int THROTTLE_CHANNEL = 4;   // LEDC channel on its own timer, so the buzzer's tone can't change its 50 Hz
const uint32_t NEUTRAL_US = 1500; // ESC "stop"

// Alarm limits, tuned for the RC car demo. For a real car: OVERSPEED 60 / 5 s, SURGE and BRAKE 15.
const float ACCIDENT_VIB = 3;        // m/s2 RMS over 1 s
const float ROLLOVER_DEG = 60;       // pitch or roll beyond this
const float OVERSPEED_KMPH = 10;     // over this for OVERSPEED_MS
const uint32_t OVERSPEED_MS = 2000;
const float SURGE_KMPH = 5;          // gained within SPEED_SPAN_MS = sudden speed-up
const float BRAKE_KMPH = 5;          // lost within SPEED_SPAN_MS = hard braking
const uint32_t SPEED_SPAN_MS = 2000;
const float TEMP_RISE_C = 5;         // gained within 30 s = heating up fast
const float TEMP_CLEAR_C = 2;        // the "too hot" alarm stops this far below its limit
const int HEALTH_ALARM = 50;         // score below this

const uint32_t SAMPLE_HZ = 100;  // MPU6050 samples per second
const uint32_t BUF_LEN = 512;    // samples kept for the dashboard (~5 s)
const uint32_t MAX_SEND = 250;   // samples per /data response

// MPU6050 ranges: +-4 g and +-500 deg/s
const float ACCEL_SCALE = 9.80665f / 8192.0f;  // m/s^2 per LSB
const float GYRO_SCALE = 1.0f / 65.5f;         // deg/s per LSB

// ---------------- State ----------------
WebServer server(80);
DNSServer dns;  // answers every name with 192.168.4.1, so phones' "internet check" reaches us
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

static OneWire tempBus(TEMP_PIN);
static float tempC = NAN;  // NAN = probe missing or bad reading

// Settings changed from the dashboard or app, kept over power-off.
static Preferences prefs;
static float tempLimit = 50;       // deg C
static bool buzzerOn = true;
static uint8_t buzzerType = 0;     // 0 = beeps on steady power (active), 1 = needs a tone (passive), 2 = module that beeps on LOW
static bool carOn = true;          // off = ESC held at neutral, so the motor can't run

enum AlarmId { AL_ACCIDENT, AL_ROLLOVER, AL_OVERSPEED, AL_SURGE, AL_BRAKE, AL_TEMP, AL_TEMPRISE, AL_HEALTH, AL_COUNT };
static const char *const ALARM_KEYS[AL_COUNT] = {"accident", "rollover", "overspeed", "surge", "brake", "temp", "temprise", "health"};
static bool alarmActive[AL_COUNT];
struct Event { uint32_t n, ms; uint8_t id; char msg[80]; };
const int EVENT_KEEP = 8;
static Event events[EVENT_KEEP];
static uint32_t eventCount = 0;     // total so far; event n sits in events[(n - 1) % EVENT_KEEP]

static float faultSeverity[HEALTH_FAULTS];  // smoothed, 0..1
static uint32_t healthWindows = 0;  // driving windows seen; the score appears after HEALTH_MIN
const uint32_t HEALTH_MIN = 5;      // 10 s of driving

static File logFile;
static char logName[16] = "";
static uint32_t logRows = 0;

static uint32_t bootId;
RTC_NOINIT_ATTR uint32_t resetsSincePowerOn;  // survives software resets
static const char *resetReason = "unknown";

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

// Copies up to max samples starting at nextSeq. A reader more than BUF_LEN behind skips ahead.
static uint32_t takeSamples(uint32_t &nextSeq, Sample *out, uint32_t max) {
  portENTER_CRITICAL(&ringMux);
  uint32_t count = sampleCount;
  if (count - nextSeq > BUF_LEN) nextSeq = count - BUF_LEN;
  uint32_t n = count - nextSeq;
  if (n > max) n = max;
  for (uint32_t i = 0; i < n; i++) out[i] = ring[(nextSeq + i) % BUF_LEN];
  portEXIT_CRITICAL(&ringMux);
  return n;
}

// ---------------- DS18B20 ----------------
// Once a second: read the conversion started a second ago, then start the next one.
// Never waits for the 750 ms conversion, so the loop keeps running.
static void serviceTemp() {
  static uint32_t last = 0;
  static bool pending = false;
  if (last && millis() - last < 1000) return;
  last = millis();
  if (pending) {
    uint8_t d[9];
    bool ok = tempBus.reset();
    if (ok) {
      tempBus.skip();  // one sensor on the wire
      tempBus.write(0xBE);
      for (uint8_t &b : d) b = tempBus.read();
      ok = OneWire::crc8(d, 8) == d[8] && d[4] != 0;  // d[4] = config byte, never 0 on a real reply
    }
    int16_t raw = (int16_t)(d[1] << 8 | d[0]);
    tempC = ok && raw != 0x0550 ? raw / 16.0f : NAN;  // 0x0550 = 85.00 C, the "no conversion yet" value
  }
  pending = tempBus.reset();
  if (pending) {
    tempBus.skip();
    tempBus.write(0x44);  // start a conversion
  } else {
    tempC = NAN;  // nothing answered: probe unplugged or no pull-up
  }
}

// ---------------- Buzzer ----------------
static int beepsLeft = 0;

static void buzzerWrite(bool on) {
  static bool toneOn = false;
  if (toneOn) {
    ledcDetach(BUZZER_PIN);
    pinMode(BUZZER_PIN, OUTPUT);  // a passive buzzer must rest at LOW, or it would heat up
    digitalWrite(BUZZER_PIN, LOW);
    toneOn = false;
  }
  if (buzzerType != 1) digitalWrite(BUZZER_PIN, on == (buzzerType == 0) ? HIGH : LOW);
  else if (on) toneOn = ledcAttach(BUZZER_PIN, 2700, 8) && ledcWrite(BUZZER_PIN, 128);
  else digitalWrite(BUZZER_PIN, LOW);
}

// Three beeps for each new alarm, then one a second for as long as the car is too hot,
// rolled over or speeding. Never blocks.
static void serviceBuzzer() {
  static uint32_t next = 0;
  static bool on = false;
  if ((int32_t)(millis() - next) < 0) return;
  bool lasting = buzzerOn && (alarmActive[AL_TEMP] || alarmActive[AL_ROLLOVER] || alarmActive[AL_OVERSPEED]);
  if (on) {
    on = false;
    next = millis() + (beepsLeft ? 120 : 850);
  } else if (beepsLeft || lasting) {
    if (beepsLeft) beepsLeft--;
    on = true;
    next = millis() + 150;
  } else return;
  buzzerWrite(on);
}

// ---------------- Alarms ----------------
// Logs an event each time its condition turns on, so one long episode is one alert.
static void raiseAlarm(AlarmId id, bool on, const char *fmt, ...) {
  if (on && !alarmActive[id]) {
    Event &e = events[eventCount % EVENT_KEEP];
    e.n = ++eventCount;
    e.ms = millis();
    e.id = id;
    va_list args;
    va_start(args, fmt);
    vsnprintf(e.msg, sizeof e.msg, fmt, args);
    va_end(args);
    if (buzzerOn) beepsLeft = 3;
  }
  alarmActive[id] = on;
}

static void checkMotion() {
  static Sample last[SAMPLE_HZ];  // the last second
  uint32_t n = 0;
  if (mpuOk) {
    uint32_t from = sampleCount > SAMPLE_HZ ? sampleCount - SAMPLE_HZ : 0;
    n = takeSamples(from, last, SAMPLE_HZ);
  }
  if (n < SAMPLE_HZ / 2) { alarmActive[AL_ACCIDENT] = alarmActive[AL_ROLLOVER] = false; return; }
  float mean = 0, ss = 0, g[3] = {0, 0, 0};
  static float mag[SAMPLE_HZ];
  for (uint32_t i = 0; i < n; i++) {
    const int16_t *v = last[i].v;
    mean += mag[i] = sqrtf((float)v[0] * v[0] + (float)v[1] * v[1] + (float)v[2] * v[2]) * ACCEL_SCALE;
    if (i >= n / 2) for (int k = 0; k < 3; k++) g[k] += v[k];  // tilt uses the last half second
  }
  mean /= n;
  for (uint32_t i = 0; i < n; i++) ss += (mag[i] - mean) * (mag[i] - mean);
  float vib = sqrtf(ss / n);
  float pitch = atan2f(-g[0], hypotf(g[1], g[2])) * RAD_TO_DEG, roll = atan2f(g[1], g[2]) * RAD_TO_DEG;
  raiseAlarm(AL_ACCIDENT, vib > ACCIDENT_VIB, "Possible accident: vibration %.1f m/s2 (limit %.0f)", vib, ACCIDENT_VIB);
  raiseAlarm(AL_ROLLOVER, fabsf(pitch) > ROLLOVER_DEG || fabsf(roll) > ROLLOVER_DEG,
             "Vehicle rolled over: pitch %.0f deg, roll %.0f deg", pitch, roll);
}

static void checkSpeed() {
  static struct { uint32_t ms; float v; } hist[16];
  static int n = 0;
  static uint32_t overSince = 0;
  bool fix = gps.location.isValid() && gps.location.age() < 3000 && gps.speed.isValid() && gps.speed.age() < 3000;
  if (!fix) {
    n = 0;
    overSince = 0;
    alarmActive[AL_SURGE] = alarmActive[AL_BRAKE] = alarmActive[AL_OVERSPEED] = false;
    return;
  }
  uint32_t now = millis();
  if (gps.speed.isUpdated()) {
    float v = gps.speed.kmph();  // also clears isUpdated
    while (n && (n == 16 || now - hist[0].ms > SPEED_SPAN_MS + 200)) memmove(hist, hist + 1, --n * sizeof hist[0]);
    hist[n].ms = now;
    hist[n++].v = v;
    float lo = v, hi = v;
    for (int i = 0; i < n; i++) { lo = min(lo, hist[i].v); hi = max(hi, hist[i].v); }
    raiseAlarm(AL_SURGE, v - lo > SURGE_KMPH, "Sudden speed-up: +%.0f km/h in 2 s, now %.0f km/h", v - lo, v);
    raiseAlarm(AL_BRAKE, hi - v > BRAKE_KMPH, "Hard braking: -%.0f km/h in 2 s, now %.0f km/h", hi - v, v);
    if (v <= OVERSPEED_KMPH) overSince = 0;
    else if (!overSince) overSince = now;
    raiseAlarm(AL_OVERSPEED, overSince && now - overSince >= OVERSPEED_MS,
               "Overspeeding: %.0f km/h (limit %.0f km/h)", v, OVERSPEED_KMPH);
  }
}

static float tempHist[31];  // one reading a second, newest last; NAN = none
static void checkTemp() {
  static bool first = true;
  if (first) { for (float &t : tempHist) t = NAN; first = false; }
  memmove(tempHist, tempHist + 1, 30 * sizeof(float));
  tempHist[30] = tempC;
  if (isnan(tempC)) { alarmActive[AL_TEMP] = alarmActive[AL_TEMPRISE] = false; return; }
  float lo = tempC;
  for (float t : tempHist) if (t < lo) lo = t;  // false for NAN
  raiseAlarm(AL_TEMP, tempC >= tempLimit - (alarmActive[AL_TEMP] ? TEMP_CLEAR_C : 0),
             "Too hot: %.1f C (limit %.0f C)", tempC, tempLimit);
  raiseAlarm(AL_TEMPRISE, tempC - lo >= TEMP_RISE_C, "Temperature rising fast: +%.1f C in 30 s, now %.1f C", tempC - lo, tempC);
}

static void serviceAlarms() {
  static uint32_t lastFast = 0, lastTemp = 0;
  checkSpeed();
  if (millis() - lastFast >= 100) { lastFast = millis(); checkMotion(); }
  if (millis() - lastTemp >= 1000) { lastTemp = millis(); checkTemp(); }
}

// ---------------- Health score ----------------
static int healthScore() {  // 0..100, or -1 until there is enough driving
  if (healthWindows < HEALTH_MIN) return -1;
  float worst = 0;
  for (float s : faultSeverity) worst = max(worst, s);
  return lroundf(100 * (1 - worst));
}

static int worstFault() {
  int w = 0;
  for (int i = 1; i < HEALTH_FAULTS; i++) if (faultSeverity[i] > faultSeverity[w]) w = i;
  return w;
}

// Every 2 s of samples: run the model if the car was driving, and average it into the score.
static void serviceHealth() {
  static float win[HEALTH_N][6];
  static uint32_t nextSeq = 0, have = 0, startMs = 0;
  static float heatHist[31];  // temperature per window, for the 1 min heating rate
  static int heatN = 0;
  static Sample chunk[50];
  uint32_t n = takeSamples(nextSeq, chunk, min((uint32_t)50, HEALTH_N - have));
  nextSeq += n;
  for (uint32_t i = 0; i < n; i++) {
    if (!have) startMs = chunk[i].ms;
    for (int k = 0; k < 6; k++) win[have][k] = chunk[i].v[k] * (k < 3 ? ACCEL_SCALE : GYRO_SCALE);
    have++;
    if (have == HEALTH_N) {
      have = 0;
      if (chunk[i].ms - startMs > 2200) return;  // samples went missing: the frequencies would be wrong
      float heating = 0;
      if (isnan(tempC)) heatN = 0;
      else {
        if (heatN == 31) memmove(heatHist, heatHist + 1, --heatN * sizeof(float));
        heatHist[heatN++] = tempC;
        if (heatN > 10) heating = (tempC - heatHist[0]) / ((heatN - 1) * 2 / 60.0f);
      }
      float g[3] = {0, 0, 0}, f[HEALTH_FEATURES], sev[HEALTH_FAULTS];
      for (int j = 0; j < HEALTH_N; j++) for (int k = 0; k < 3; k++) g[k] += win[j][k];
      float norm = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
      healthFeatures(win, tempC, heating, f);
      if (f[0] <= 0.15f || g[2] < 0.5f * norm) return;  // parked, or tilted past 60 degrees
      healthPredict(f, sev);
      healthWindows++;
      float a = max(0.12f, 1.0f / healthWindows);  // plain average at first, then about the last 15 s
      for (int j = 0; j < HEALTH_FAULTS; j++) faultSeverity[j] += a * (sev[j] - faultSeverity[j]);
      int score = healthScore();
      raiseAlarm(AL_HEALTH, score >= 0 && score < HEALTH_ALARM + (alarmActive[AL_HEALTH] ? 5 : 0),
                 "Vehicle health low: %d/100, %s", score, HEALTH_FAULT_NAMES[worstFault()]);
      return;
    }
  }
}

// ---------------- Car on/off ----------------
static volatile uint32_t rxRise = 0, rxPulse = NEUTRAL_US, rxAt = 0;

static void IRAM_ATTR onThrottlePulse() {
  uint32_t t = micros();
  if (digitalRead(THROTTLE_IN_PIN)) { rxRise = t; return; }
  uint32_t w = t - rxRise;
  if (w >= 800 && w <= 2200) { rxPulse = w; rxAt = t; }  // ignore glitches
}

static bool receiverSeen() { return micros() - rxAt < 100000; }

// On: pass the remote's throttle straight to the ESC. Off, or no receiver signal: neutral.
static void serviceThrottle() {
  uint32_t us = carOn && receiverSeen() ? rxPulse : NEUTRAL_US;
  static uint32_t lastUs = 0;
  if (us == lastUs) return;
  lastUs = us;
  ledcWrite(THROTTLE_OUT_PIN, us * 65535UL / 20000UL);  // 50 Hz frame = 20000 us
}

// ---------------- Settings ----------------
// One command, the same over WiFi (POST /config?c=...) and USB ("C..." line):
// t45 = temperature limit, b0/b1 = buzzer off/on, i0/i1/i2 = buzzer type, x = test beep, p0/p1 = car off/on.
static bool applyCommand(const char *c) {
  if (c[0] == 't') {
    float v = atof(c + 1);
    if (!(v >= 20 && v <= 120)) return false;
    tempLimit = v;
    prefs.putFloat("tempLimit", v);
  } else if (c[0] == 'b' && (c[1] == '0' || c[1] == '1')) {
    buzzerOn = c[1] == '1';
    if (!buzzerOn) beepsLeft = 0;
    prefs.putBool("buzzer", buzzerOn);
  } else if (c[0] == 'i' && c[1] >= '0' && c[1] <= '2') {
    buzzerWrite(false);  // stop the old type first
    buzzerType = c[1] - '0';
    prefs.putUChar("buzzerType", buzzerType);
    buzzerWrite(false);
    beepsLeft = 3;
  } else if (c[0] == 'p' && (c[1] == '0' || c[1] == '1')) {
    carOn = c[1] == '1';
    prefs.putBool("carOn", carOn);
  } else if (c[0] == 'x') {
    beepsLeft = 3;
  } else return false;
  return true;
}

// ---------------- Web ----------------
// Lets a dashboard opened from another car or the laptop read this car, but not a website on the internet.
static void allowLocalPages() {
  String o = server.header("Origin");
  if (!o.startsWith("http://")) return;
  String host = o.substring(7);
  int colon = host.indexOf(':');
  if (colon >= 0) host = host.substring(0, colon);
  IPAddress ip;
  if (host.endsWith(".local") || host == "localhost" ||
      (ip.fromString(host) && (ip[0] == 10 || ip[0] == 127 || (ip[0] == 192 && ip[1] == 168) || (ip[0] == 172 && ip[1] >= 16 && ip[1] < 32))))
    server.sendHeader("Access-Control-Allow-Origin", o);
}

static void handleConfig() {
  allowLocalPages();
  bool ok = applyCommand(server.arg("c").c_str());
  server.send(ok ? 200 : 400, "text/plain", ok ? "ok" : "bad command");
}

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
  char temp[12] = "null";
  if (!isnan(tempC)) snprintf(temp, sizeof temp, "%.2f", tempC);
  char sta[20] = "null";  // our address on the phone's hotspot, when joined
  if (WIFI_ENABLED && WiFi.status() == WL_CONNECTED) snprintf(sta, sizeof sta, "\"%s\"", WiFi.localIP().toString().c_str());

  int len = snprintf(out, size,
    "\"sta\":%s,\"tempC\":%s,\"boot\":%lu,\"up\":%lu,\"rst\":\"%s\",\"resets\":%lu,\"heap\":%lu,\"wifi\":%s,\"clients\":%d,"
    "\"hz\":%lu,\"mpu\":%s,\"mpuAddr\":%u,\"whoami\":%u,\"mpuErr\":%lu,\"as\":%.8f,\"gs\":%.8f,"
    "\"gps\":{\"chars\":%lu,\"good\":%lu,\"bad\":%lu,\"fix\":%s,\"lat\":%s,\"lon\":%s,\"kmph\":%s,\"alt\":%s,"
    "\"sats\":%lu,\"inView\":%d,\"hdop\":%s,\"utc\":%s}",
    sta, temp, (unsigned long)bootId, (unsigned long)millis(), resetReason, (unsigned long)resetsSincePowerOn,
    (unsigned long)ESP.getFreeHeap(), WIFI_ENABLED ? "true" : "false",
    WIFI_ENABLED ? WiFi.softAPgetStationNum() : 0,
    (unsigned long)SAMPLE_HZ, mpuOk ? "true" : "false", mpuAddr, mpuWhoAmI, (unsigned long)mpuErrors,
    ACCEL_SCALE, GYRO_SCALE,
    (unsigned long)gps.charsProcessed(), (unsigned long)gps.passedChecksum(), (unsigned long)gps.failedChecksum(),
    fix ? "true" : "false",
    lat, lon, spd, alt, (unsigned long)gps.satellites.value(), atoi(satsInView.value()), hdop, utc);

  int score = healthScore();
  len += snprintf(out + len, size - len, ",\"health\":{\"score\":%s,\"cause\":\"%s\",\"windows\":%lu,\"sev\":[%.2f,%.2f,%.2f,%.2f]}",
                  score < 0 ? "null" : String(score).c_str(), score >= 0 && score < 80 ? HEALTH_FAULT_NAMES[worstFault()] : "",
                  (unsigned long)healthWindows, faultSeverity[0], faultSeverity[1], faultSeverity[2], faultSeverity[3]);
  len += snprintf(out + len, size - len, ",\"cfg\":{\"tempLimit\":%.0f,\"buzzer\":%s,\"buzzerType\":%u,\"carOn\":%s,\"rx\":%s},\"active\":[",
                  tempLimit, buzzerOn ? "true" : "false", buzzerType, carOn ? "true" : "false", receiverSeen() ? "true" : "false");
  bool first = true;
  for (int i = 0; i < AL_COUNT; i++) if (alarmActive[i]) {
    len += snprintf(out + len, size - len, "%s\"%s\"", first ? "" : ",", ALARM_KEYS[i]);
    first = false;
  }
  len += snprintf(out + len, size - len, "],\"events\":[");
  uint32_t oldest = eventCount > EVENT_KEEP ? eventCount - EVENT_KEEP : 0;
  for (uint32_t n = oldest; n < eventCount; n++) {
    const Event &e = events[n % EVENT_KEEP];
    len += snprintf(out + len, size - len, "%s{\"n\":%lu,\"t\":%lu,\"k\":\"%s\",\"m\":\"%s\"}", n == oldest ? "" : ",",
                    (unsigned long)e.n, (unsigned long)e.ms, ALARM_KEYS[e.id], e.msg);
  }
  return len + snprintf(out + len, size - len, "]");
}

// GET /data?since=N  ->  status + every sample after seq N (or the last second).
static void handleData() {
  static Sample batch[MAX_SEND];
  static char out[MAX_SEND * 56 + 3072];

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
  allowLocalPages();
  server.send_P(200, "application/json", out, len);
}

// ---------------- USB ----------------
// While usb_bridge.py keeps sending "S" (once a second), stream every sample as
// "D,seq,ms,ax,ay,az,gx,gy,gz" and the status once a second as "J,{...}".
// Without it the Serial Monitor only shows the 1 s status line.
static void serviceUsbStream() {
  static uint32_t lastKeepalive = 0, nextSeq = 0, lastStatus = 0;
  static bool streaming = false;
  static char cmd[12];
  static int cmdLen = -1;  // -1 = not inside a "C..." settings line
  while (Serial.available()) {
    char ch = Serial.read();
    if (cmdLen >= 0) {
      if (ch == '\n') { cmd[cmdLen] = 0; cmdLen = -1; applyCommand(cmd); }
      else if (cmdLen < (int)sizeof cmd - 1) cmd[cmdLen++] = ch;
      else cmdLen = -1;
      continue;
    }
    if (ch == 'C') { cmdLen = 0; continue; }
    if (ch != 'S') continue;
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
    uint32_t n = takeSamples(nextSeq, chunk, 32);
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
    static char line[2560];
    int len = snprintf(line, sizeof line, "J,{");
    len += writeStatus(line + len, sizeof line - len);
    snprintf(line + len, sizeof line - len, "}\n");
    Serial.print(line);
  }
}

// ---------------- microSD log ----------------
static bool sdOpen() {
  if (!SD.begin(SD_CS) && !SD.begin(SD_CS, SPI, 4000000)) return false;
  int i = 1;
  for (; i < 1000; i++) {
    snprintf(logName, sizeof logName, "/log_%03d.csv", i);
    if (!SD.exists(logName)) break;
  }
  if (i == 1000 || !(logFile = SD.open(logName, FILE_WRITE))) {  // card full of logs: never overwrite one
    SD.end();
    return false;
  }
  logFile.println("ms,ax,ay,az,gx,gy,gz,lat,lon,kmph,alt_m,sats,hdop,utc,temp_c");  // m/s^2, deg/s, deg C
  logFile.flush();
  logRows = 0;
  Serial.printf("microSD: logging to %s\n", logName);
  return true;
}

// Writes every new sample with the latest GPS fix. With no card, retries every 5 s.
static void serviceSdLog() {
  static uint32_t nextSeq = 0, lastFlush = 0, lastTry = 0;
  if (!logFile) {
    if (lastTry && millis() - lastTry < 5000) return;
    lastTry = millis();
    if (!sdOpen()) return;
    nextSeq = sampleCount;
  }

  char g[128];  // GPS and temperature columns, empty when there is no reading
  bool fix = gps.location.isValid() && gps.location.age() < 3000;
  int gl = fix ? snprintf(g, sizeof g, ",%.6f,%.6f", gps.location.lat(), gps.location.lng()) : snprintf(g, sizeof g, ",,");
  gl += (fix && gps.speed.isValid()) ? snprintf(g + gl, sizeof g - gl, ",%.2f", gps.speed.kmph()) : snprintf(g + gl, sizeof g - gl, ",");
  gl += (fix && gps.altitude.isValid()) ? snprintf(g + gl, sizeof g - gl, ",%.1f", gps.altitude.meters()) : snprintf(g + gl, sizeof g - gl, ",");
  gl += snprintf(g + gl, sizeof g - gl, ",%lu,", (unsigned long)gps.satellites.value());
  if (gps.hdop.isValid()) gl += snprintf(g + gl, sizeof g - gl, "%.2f", gps.hdop.hdop());
  if (gps.date.isValid() && gps.time.isValid() && gps.date.year() >= 2020)  // no fix yet = year 2000 zeros
    gl += snprintf(g + gl, sizeof g - gl, ",%04d-%02d-%02dT%02d:%02d:%02dZ", gps.date.year(), gps.date.month(), gps.date.day(),
                   gps.time.hour(), gps.time.minute(), gps.time.second());
  else gl += snprintf(g + gl, sizeof g - gl, ",");
  if (!isnan(tempC)) snprintf(g + gl, sizeof g - gl, ",%.2f", tempC);
  else snprintf(g + gl, sizeof g - gl, ",");

  static Sample chunk[32];
  static char buf[32 * 192];
  for (;;) {
    uint32_t n = takeSamples(nextSeq, chunk, 32);
    if (!n) break;
    int len = 0;
    for (uint32_t i = 0; i < n; i++) {
      const Sample &s = chunk[i];
      len += snprintf(buf + len, sizeof buf - len, "%lu,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f%s\n", (unsigned long)s.ms,
                      s.v[0] * ACCEL_SCALE, s.v[1] * ACCEL_SCALE, s.v[2] * ACCEL_SCALE,
                      s.v[3] * GYRO_SCALE, s.v[4] * GYRO_SCALE, s.v[5] * GYRO_SCALE, g);
    }
    nextSeq += n;
    if (logFile.write((const uint8_t *)buf, len) != (size_t)len) {  // card pulled or full
      Serial.printf("microSD: write failed, %s closed. Retrying in 5 s.\n", logName);
      logFile.close();
      SD.end();
      return;
    }
    logRows += n;
  }
  if (millis() - lastFlush >= 1000) {
    lastFlush = millis();
    logFile.flush();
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
  prefs.begin("car");
  tempLimit = prefs.getFloat("tempLimit", tempLimit);
  buzzerOn = prefs.getBool("buzzer", buzzerOn);
  buzzerType = prefs.getUChar("buzzerType", buzzerType);
  buzzerWrite(false);  // set the level before the pin drives it, so it doesn't click on at power-up
  pinMode(BUZZER_PIN, OUTPUT);
  buzzerWrite(false);
  if (buzzerOn) beepsLeft = 1;  // one beep at start = buzzer wired right
  carOn = prefs.getBool("carOn", carOn);
  ledcAttachChannel(THROTTLE_OUT_PIN, 50, 16, THROTTLE_CHANNEL);
  ledcWrite(THROTTLE_OUT_PIN, NEUTRAL_US * 65535UL / 20000UL);
  pinMode(THROTTLE_IN_PIN, INPUT);
  attachInterrupt(THROTTLE_IN_PIN, onThrottlePulse, CHANGE);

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

  Serial.printf("\n\n=== WrenchWise booting (reset reason: %s, resets since power-on: %lu) ===\n",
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

  if (!WIFI_ENABLED) {
    Serial.println("WiFi is OFF (WIFI_ENABLED = false). Run start_usb_dashboard.bat on the laptop.");
    return;
  }
  WiFi.mode(WIFI_AP_STA);
  WiFi.setHostname(HOSTNAME);  // the name shown in the phone's hotspot device list
  WiFi.softAP(AP_SSID, AP_PASS, 6, 0, 4);
  WiFi.setTxPower(WIFI_TX_POWER);
  Serial.printf("WiFi network \"%s\" (password \"%s\") -> open http://%s\n", AP_SSID, AP_PASS,
                WiFi.softAPIP().toString().c_str());
  if (HOTSPOT_SSID[0]) {
    WiFi.setAutoReconnect(true);  // keeps retrying in the background; nothing here blocks
    WiFi.begin(HOTSPOT_SSID, HOTSPOT_PASS);
    Serial.printf("Joining hotspot \"%s\" in the background\n", HOTSPOT_SSID);
  }
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);

  static const char *wantedHeaders[] = {"Origin"};
  server.collectHeaders(wantedHeaders, 1);
  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.on("/config", HTTP_POST, handleConfig);
  // Android drops a WiFi with "no internet" and sends traffic over mobile data instead.
  // Answering its check with 204 marks the network as OK, so the phone stays on it.
  dns.start(53, "*", WiFi.softAPIP());
  server.on("/generate_204", [] { server.send(204); });
  server.on("/gen_204", [] { server.send(204); });
  server.onNotFound([] { server.sendHeader("Location", "/"); server.send(302); });
  server.begin();
}

void loop() {
  while (Serial2.available()) gps.encode(Serial2.read());
  if (WIFI_ENABLED) { dns.processNextRequest(); server.handleClient(); }
  serviceUsbStream();
  serviceTemp();
  serviceAlarms();
  serviceHealth();
  serviceBuzzer();
  serviceThrottle();
  serviceSdLog();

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
    static bool staWasUp = false;
    bool staUp = WIFI_ENABLED && WiFi.status() == WL_CONNECTED;
    if (staUp != staWasUp) {
      staWasUp = staUp;
      if (staUp) Serial.printf("Hotspot joined -> open http://%s or http://%s.local\n", WiFi.localIP().toString().c_str(), HOSTNAME);
      else Serial.println("Hotspot lost - still reachable on CarTelemetry (192.168.4.1)");
    }
    Serial.printf("t=%lus samples=%lu mpu=%s |a|=%.2f m/s2 gps_chars=%lu fix=%s sats=%lu in_view=%s clients=%d sd=%s rows=%lu temp=%.2fC\n",
                  (unsigned long)(millis() / 1000), (unsigned long)count, mpuOk ? "ok" : "MISSING", amag,
                  (unsigned long)gps.charsProcessed(), gps.location.isValid() ? "yes" : "no",
                  (unsigned long)gps.satellites.value(), satsInView.isValid() ? satsInView.value() : "?",
                  WIFI_ENABLED ? WiFi.softAPgetStationNum() : 0, logFile ? logName : "NO-CARD",
                  (unsigned long)logRows, tempC);
  }
  delay(1);
}
