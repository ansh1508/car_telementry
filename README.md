# WrenchWise: ESP32 + MPU6050 + GPS + temperature probe

When the ESP32 gets power it starts reading the sensors and makes the data available to a live dashboard in one of two ways:

- **USB mode:** the ESP32 sends the data over its USB cable. Double-click `start_usb_dashboard.bat` and the dashboard opens on the laptop.
- **WiFi mode:** the ESP32 creates its own WiFi network and serves the dashboard itself, with no laptop needed.

Both modes show the same dashboard. There is also an **Android app**, see [android/README.md](android/README.md).

- **MPU6050:** acceleration and rotation, 100 samples per second
- **GPS:** position, speed, altitude and satellites, once per second
- **DS18B20 probe:** temperature, once per second, for example taped to the motor
- **Dashboard:** live charts, vibration level, jolts, tilt, GPS track, temperature, hotspot status
- **Satellite map:** the path you drove, drawn in yellow on Esri satellite imagery. It needs internet, so it works in USB mode on a laptop; offline (WiFi mode) the plain track shows instead. Drag the map to look around; it follows the car again after 15 s.
- **Locate the car:** the car is a labelled dot with a circle showing GPS accuracy. **Locate car** jumps back to it, and **Open in Google Maps** gives directions to it. If the GPS loses its fix or the ESP32 goes offline, the dot turns grey and shows when and where it was last seen. That last position is kept in the browser, so it survives a page reload.
- **Buzzer:** sounds on every alarm, with or without a phone or laptop
- **Car on/off:** from the app or dashboard. Off holds the motor at "stop"; steering still works
- **Vehicle health:** a score out of 100 and the likely fault, from an AI model that runs on the ESP32
- **Recording:** every sample is saved to the microSD card automatically from power-on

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
| microSD | VCC | VIN (5V) |
| microSD | GND | GND |
| microSD | CS | GPIO5 |
| microSD | SCK | GPIO18 |
| microSD | MISO | GPIO19 |
| microSD | MOSI | GPIO23 |
| DS18B20 | Red (VCC) | 3V3 |
| DS18B20 | Black (GND) | GND |
| DS18B20 | Yellow (DATA) | GPIO4, plus a **4.7 kΩ resistor from yellow to red (3V3)** |
| Buzzer (2 legs) | Long leg (+) | GPIO27, through a **100 Ω resistor** (up to 220 Ω) |
| Buzzer | Short leg (−) | GND |
| RC receiver | Throttle channel (CH2) signal pin | GPIO25 |
| RC receiver | Throttle channel − (GND) | GND |
| Motor ESC lead | White (signal) | GPIO26 |
| Motor ESC lead | Red and black | Receiver CH2 + and −, as before (use jumper wires) |

**Car on/off:** the ESP32 sits between the receiver and the ESC on the throttle channel only. When the car is on, it copies the remote's throttle to the ESC; when it's off, or the receiver signal is missing, it sends "stop". If your receiver's signal is 5 V instead of 3.3 V (check with a multimeter), use a divider: 10 kΩ from the signal to GPIO25, and 20 kΩ from GPIO25 to GND. A single resistor in series is not enough.

The buzzer beeps once at power-on. If it only clicks, stays silent or never stops, press **Change buzzer type** on the dashboard or in the app until it beeps three times.

Diagrams: [docs/wiring_diagram.png](docs/wiring_diagram.png) and [docs/breadboard_layout.png](docs/breadboard_layout.png).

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
3. Libraries needed: **TinyGPSPlus** and **OneWire**, both already installed. The MPU6050 is read directly, so it needs no library.
4. Click Upload.

## 4a. Use it over USB (works now)

1. Close the Arduino IDE, since its Serial Monitor holds the port.
2. Plug the ESP32 into the laptop.
3. Double-click **`start_usb_dashboard.bat`**. The first time, it installs `pyserial`.
4. The dashboard opens at **http://127.0.0.1:8080**. Keep the black window open while you use it, and close it to stop.

The bridge finds the ESP32's port by itself. If it picks the wrong one, run `python usb_bridge.py --port COM5`. If the cable comes out, the page shows "Disconnected" and recovers when you plug it back in.

## 4b. Use the app and the dashboard with no cable

1. Turn on the phone's hotspot (the one in `secrets.h`; see the hotspot section below).
2. Join the laptop to that hotspot.
3. Switch on the car's battery.
4. Double-click **`start_wireless_dashboard.bat`** on the laptop, and open the WrenchWise app on the phone. Both find the car by themselves and work at the same time.

If the laptop doesn't find the car, run `start_wireless_dashboard.bat <address>` with the address the app shows after "Live". Close the USB dashboard window first, since both use the same page address.

### Several cars

The **My cars** column lists every car with its health score and any active alarm. Click one to see its full dashboard. Car 1 is the car you're connected to. Cars marked **Demo** show made-up data. **+ Add car** adds another real car (another ESP32 with this firmware on the same network) by its address, or a demo car if you leave the address empty. The list is kept in that browser.

### Without the laptop script

1. Power the ESP32 from USB or a power bank. It starts by itself.
2. On a phone or laptop, join the WiFi network **`CarTelemetry`** with the password **`car12345`**.
3. Open **http://192.168.4.1**.

### Satellite map on the phone: use your phone's hotspot

The `CarTelemetry` network has no internet, so on it the map shows only the plain track. To get the satellite map, let the ESP32 join your phone's hotspot:

1. Copy `secrets.example.h` to `secrets.h`, type your hotspot name and password into it, then upload. Git ignores `secrets.h`, so the password stays on your PC.
2. Turn the phone's hotspot on. Within a few seconds the ESP32 joins it, and `cartelemetry` appears in the hotspot's connected-devices list.
3. On the same phone, open **http://cartelemetry.local**. If that doesn't load, use the IP address shown for `cartelemetry` in the hotspot's device list, or printed on the Serial Monitor (`Hotspot joined -> open http://...`).

The phone keeps its mobile data, so the satellite map and Google Maps directions work. `CarTelemetry` stays on as a backup: if the hotspot is off, the dashboard is still at http://192.168.4.1. Once connected, the dashboard's **Phone hotspot** tile shows the address.

Notes:
- The ESP32 answers Android's internet check, so phones stay on `CarTelemetry` and don't silently switch to mobile data. If an old phone still warns "no internet", choose **stay connected**, or turn off mobile data.
- A laptop on `CarTelemetry` has no internet while it's connected.
- The GPS needs open sky. Indoors it shows "no fix". Outdoors the first fix can take a few minutes.
- Range is about 15–20 m at the low WiFi power set for stability. See settings.

## 5. Record runs (data for the model later)

With a card in (FAT32, up to 32 GB), the ESP32 logs from the moment it gets power, so switching on the car's battery is enough. Each power-on starts a new file, `log_001.csv`, `log_002.csv`, and so on. The file is saved every second, so switching off loses at most the last second. If the card is missing or pulled out, the ESP32 tries again every 5 seconds. The Serial Monitor status line shows `sd=log_003.csv rows=...`, or `sd=NO-CARD`.

Columns: `ms, ax, ay, az, gx, gy, gz, lat, lon, kmph, alt_m, sats, hdop, utc, temp_c`. That is one row per sample (100 per second). Acceleration is in m/s², rotation is in deg/s, and `ms` is the time since power-on. The GPS columns hold the latest fix and are empty until the GPS has one. `utc` is the GPS date and time. `temp_c` is the probe's latest reading in °C, empty if the probe isn't found. A file grows by about 20–40 MB per hour, so a 16 GB card holds hundreds of hours.

## Alerts

The dashboard raises a red alert at the top, and puts ⚠ in the browser tab title, when:

| Alert | Condition | Setting in `car_telemetry.ino` |
|---|---|---|
| Too hot | Temperature reaches the limit, 50 °C at first. Stops 2 °C below it | dashboard or app |
| Temperature rising fast | Up 5 °C or more within 30 s | `TEMP_RISE_C` |
| Vehicle health low | Health score below 50 | `HEALTH_ALARM` |
| Possible accident | Vibration (the Vibration chart) above 3 m/s² | `ACCIDENT_VIB` |
| Vehicle rolled over | Pitch or roll beyond 60° | `ROLLOVER_DEG` |
| Sudden speed-up | GPS speed rises more than 5 km/h within 2 s | `SURGE_KMPH`, `SPEED_SPAN_MS` |
| Hard braking | GPS speed drops more than 5 km/h within 2 s | `BRAKE_KMPH`, `SPEED_SPAN_MS` |
| Overspeeding | Over 10 km/h for 2 s without a break | `OVERSPEED_KMPH`, `OVERSPEED_MS` |

The ESP32 decides all of these itself. Each new alarm beeps the buzzer three times, and it keeps beeping once a second while the car is too hot, rolled over or speeding. The limits are set for the RC car demo. For a real car, use 15 km/h for speed-up and braking, and 60 km/h for 5 s for overspeeding.

Each episode raises one alert, which stays until you press **Clear alerts**. Each new alert also **beeps and vibrates the phone**. Browsers only allow this after you've tapped the page once, so tap anywhere after opening the dashboard; the Android app has no such limit. Speed alerts need a GPS fix. After changing `dashboard.h`, restart `start_usb_dashboard.bat` or `start_wireless_dashboard.bat`; for WiFi mode, upload the firmware again.

## Vehicle health model

Every 2 s of driving, a random forest looks at how the car shakes and how hot it is, and estimates how bad four faults are: wheel out of balance, loose part, motor working too hard, motor overheating. The score is 100 minus the worst one, averaged over about 15 s. It appears after 10 s of driving and ignores a parked car.

**The model is trained on synthetic data** (`ml/train_health.py`), because there are no labelled runs of the real car yet. [ml/health_report.md](ml/health_report.md) shows how well it learned the simulation. Its accuracy on the real car is unknown.

```
python ml/train_health.py   # train again, writes health_model.h
python ml/test_health.py    # check the ESP32 code gives the same answers as Python (needs gcc)
```

## Settings (top of `car_telemetry.ino`)

| Setting | Default | Change it when |
|---|---|---|
| `WIFI_ENABLED` | `true` | the board resets when WiFi starts (see the power section) |
| `BUZZER_PIN` | 27 | the buzzer is wired to another pin |
| `THROTTLE_IN_PIN` / `THROTTLE_OUT_PIN` | 25 / 26 | the receiver or ESC is wired to other pins |
| `AP_SSID` / `AP_PASS` | `CarTelemetry` / `car12345` | you want a different network name or password (8+ characters) |
| `HOTSPOT_SSID` / `HOTSPOT_PASS` (in `secrets.h`) | empty (off) | you want the satellite map on your phone (see the WiFi section) |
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
