# Car telemetry: ESP32 + MPU6050 + GPS

When the ESP32 gets power it starts reading the sensors and makes the data available to a live dashboard in one of two ways:

- **USB mode (current):** the ESP32 sends the data over its USB cable. Double-click `start_usb_dashboard.bat` and the dashboard opens on the laptop.
- **WiFi mode:** the ESP32 creates its own WiFi network and serves the dashboard itself, with no laptop needed. It's currently off, because this board resets when WiFi starts (see the power section). Set `WIFI_ENABLED = true` once the power problem is fixed.

Both modes show the same dashboard.

- **MPU6050:** acceleration and rotation, 100 samples per second
- **GPS:** position, speed, altitude and satellites, once per second
- **Dashboard:** live charts, vibration level, jolts, tilt, GPS track, device health
- **Satellite map:** the path you drove, drawn in yellow on Esri satellite imagery. It needs internet, so it works in USB mode on a laptop; offline (WiFi mode) the plain track shows instead. Drag the map to look around; it follows the car again after 15 s.
- **Locate the car:** the car is a labelled dot with a circle showing GPS accuracy. **Locate car** jumps back to it, and **Open in Google Maps** gives directions to it. If the GPS loses its fix or the ESP32 goes offline, the dot turns grey and shows when and where it was last seen. That last position is kept in the browser, so it survives a page reload.
- **Recording:** a button saves every sample to a CSV file on your phone or laptop, with a label such as `normal` or `wheel_weight`

## 1. Wiring

| Module | Pin | ESP32 pin |
|---|---|---|
| MPU6050 | VCC | 3V3 |
| MPU6050 | GND | GND |
| MPU6050 | SDA | GPIO21 |
| MPU6050 | SCL | GPIO22 |
| GPS (NEO-6M) | VCC | **VIN (5V)**, see the power section |
| GPS | GND | GND |
| GPS | TX | GPIO16 |
| GPS | RX | GPIO17 |

Mount the MPU6050 flat and rigidly on the chassis with the Z axis pointing up. If it hangs loose, the readings are mostly noise.

## 2. Power: fix this first

The board must stay up. If the supply voltage dips, the ESP32 resets (a "brownout"), and the dashboard keeps dropping out or never appears. WiFi draws the largest current spikes, so this gets worse once WiFi is on.

How to tell: the Serial Monitor (115200 baud) prints `reset reason: brownout` on every boot, and the dashboard shows a red alert.

Fixes, in order:
1. **Power the GPS from VIN (5V), not 3V3.** NEO-6M boards have their own regulator. This takes the GPS load off the ESP32's small 3.3 V regulator.
2. **Use a short, good USB cable** plugged straight into the laptop, not into a hub. Many thin charging cables drop too much voltage.
3. **Check for a short:** unplug the GPS VCC wire. If the resets stop, the GPS module or its wiring is the problem. Then try the same with the MPU6050.
4. **In the car**, use a USB power bank, or a 5 V supply rated for at least 1 A into VIN. Don't use the toy car's motor battery directly.
5. If you have one, put a 470–1000 µF capacitor across VIN and GND.

## 3. Flash the firmware

Arduino IDE:
1. Open `car_telemetry.ino`.
2. Board: **ESP32 Dev Module**. Port: the CP210x port (COM5 on this PC).
3. Library needed: **TinyGPSPlus**, which is already installed. The MPU6050 is read directly, so it needs no library.
4. Click Upload.

## 4a. Use it over USB (works now)

1. Close the Arduino IDE, since its Serial Monitor holds the port.
2. Plug the ESP32 into the laptop.
3. Double-click **`start_usb_dashboard.bat`**. The first time, it installs `pyserial`.
4. The dashboard opens at **http://127.0.0.1:8080**. Keep the black window open while you use it, and close it to stop.

The bridge finds the ESP32's port by itself. If it picks the wrong one, run `python usb_bridge.py --port COM5`. If the cable comes out, the page shows "Disconnected" and recovers when you plug it back in.

## 4b. Use it over WiFi (after the power fix)

Set `WIFI_ENABLED = true` at the top of `car_telemetry.ino` and upload again. Then:

1. Power the ESP32 from USB or a power bank. It starts by itself.
2. On a phone or laptop, join the WiFi network **`CarTelemetry`** with the password **`car12345`**.
3. Open **http://192.168.4.1**.

Notes:
- Phones warn "this network has no internet". Choose **stay connected**. If the page doesn't load, turn off mobile data.
- A laptop on `CarTelemetry` has no internet while it's connected.
- The GPS needs open sky. Indoors it shows "no fix". Outdoors the first fix can take a few minutes.
- Range is about 15–20 m at the low WiFi power set for stability. See settings.

## 5. Record runs (data for the model later)

Type a label, press **Start recording**, drive, press **Stop recording**, then **Download CSV**. Keep the screen on while recording, because phones slow down background pages.

CSV columns: `time_s, ax_ms2, ay_ms2, az_ms2, gx_dps, gy_dps, gz_dps, lat, lon, speed_kmph, sats, gps_fix, label`

## Alerts

The dashboard raises a red alert at the top, and puts ⚠ in the browser tab title, when:

| Alert | Condition | Setting in `dashboard.h` |
|---|---|---|
| Possible accident | Vibration (the Vibration chart) above 3 m/s² | `ACCIDENT_VIB` |
| Vehicle rolled over | Pitch or roll beyond 60° | `ROLLOVER_DEG` |
| Sudden speed-up | GPS speed rises more than 15 km/h within 2 s | `SURGE_KMPH`, `SURGE_SECS` |
| Overspeeding | Over 60 km/h for 5 s without a break | `OVERSPEED_KMPH`, `OVERSPEED_SECS` |

Each episode raises one alert, which stays until you press **Clear alerts**. Speed alerts need a GPS fix. To demo the speed alerts on foot or with a toy car, lower the limits (for example `OVERSPEED_KMPH=5`). After changing `dashboard.h`, restart `start_usb_dashboard.bat`; for WiFi mode, upload the firmware again.

## Settings (top of `car_telemetry.ino`)

| Setting | Default | Change it when |
|---|---|---|
| `WIFI_ENABLED` | `false` | the board's power is fixed and you want the WiFi dashboard |
| `AP_SSID` / `AP_PASS` | `CarTelemetry` / `car12345` | you want a different network name or password (8+ characters) |
| `WIFI_TX_POWER` | `WIFI_POWER_8_5dBm` | power is solid and you want more range: `WIFI_POWER_15dBm` |
| `GPS_RX_PIN` / `GPS_TX_PIN` | 16 / 17 | the GPS is wired to other pins |
| `GPS_BAUD` | 9600 | the dashboard says GPS data is unreadable |
| `SAMPLE_HZ` | 100 | you want more or fewer motion samples |

## Checking without WiFi

Open the Serial Monitor at 115200 baud. The board prints the reset reason at boot, then one status line per second:

```
t=12s samples=1200 mpu=ok |a|=9.79 m/s2 gps_chars=5400 fix=no sats=0 in_view=6 clients=1
```

`|a|` should be about 9.8 when the car is still. `gps_chars` should keep rising. If it stays at 0, check the GPS TX → GPIO16 wire.
