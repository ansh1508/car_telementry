# Software improvements, ranked

Ranked by how much each one improves the capstone for the effort it takes. "Effort" is a rough guess for one person.

## A. Do before the final review (biggest gain)

| # | Improvement | Why it matters | Effort |
|---|---|---|---|
| 1 | **Record real labelled RC runs and retrain the health model.** Drive 5 min normal, then with a coin taped to a wheel, a loose screw, extra weight. The SD card already logs everything. | Replaces "synthetic only" with a real accuracy number, which answers the examiners' first question | 1–2 days |
| 2 | **Run the decision engine on the RC car's SD logs and show it in the app** (Continue / Monitor / Inspect Soon / High Priority with the reason) | Connects the two repos into one product story | 1 day |
| 3 | **Trip history in the app**: each trip's route, top speed, alarms and health, replayable on the map | Makes the demo feel like a product, not a sensor readout | 1–2 days |
| 4 | **Cloud live tracking**: the ESP32 or the phone pushes position and alarms to Firestore, so a second phone sees the car from anywhere | The brief says "live tracking"; today it only works on the same WiFi | 1 day |
| 5 | **Push notifications from the cloud (FCM)** to a fleet manager's phone | Alarms then reach someone who is not next to the car | 0.5 day |
| 6 | **MPU mounting calibration**: a "car is level now" button that stores the zero angle | Stops false rollover alarms when the board is mounted at an angle | 2 h |

## B. Strong extras

| # | Improvement | Why it matters | Effort |
|---|---|---|---|
| 7 | Fleet view: many cars on one map and one list sorted by priority | Matches the business pitch (fleets of 10–100) | 1–2 days |
| 8 | Driver score per trip (harsh braking, overspeed, sharp turns) | Easy to understand, often requested by fleets | 1 day |
| 9 | Geofence: alarm when the car leaves a drawn area | Common tracker feature, cheap with GPS already in place | 0.5 day |
| 10 | Crash SMS to an emergency contact with a map link | Strong safety story for the accident alarm | 0.5 day |
| 11 | "Why" panel for the health score: which features (vibration band, heat) pushed it down | Explainability is the project's main claim | 0.5 day |
| 12 | Monthly PDF health report per vehicle | Something a fleet manager can actually hand to a mechanic | 1 day |
| 13 | Vehicle-type setting: RC (limit 50 °C) vs real car (coolant 85–105 °C) | The spec image asks for engine temperatures a real car uses | 2 h |
| 14 | Battery voltage reading (one resistor divider to an ADC pin) with a low-battery alarm | The RC battery dying looks like a fault; better to say so | 2 h + 2 resistors |

## C. Engineering quality (examiners notice these)

| # | Improvement | Why it matters | Effort |
|---|---|---|---|
| 15 | Password or token on the ESP32's `/config` and `/status` endpoints | Today anyone on the same WiFi can change settings | 0.5 day |
| 16 | Over-the-air firmware updates (ArduinoOTA) | No USB cable needed once the board is inside the car | 2 h, but flash is 90% full, so first switch to the "minimal SPIFFS" partition scheme |
| 17 | GitHub Actions: run the Python tests, the health-model C/Python parity test and the Android unit tests on every push | Shows a working engineering process | 0.5 day |
| 18 | Offline map tiles in the app | Map still works with no mobile data at the demo venue | 0.5 day |
| 19 | Predict "days until service" from the trend, not only "now" | Turns health monitoring into predictive maintenance | 2–3 days, needs real data from item 1 first |
| 20 | Compare models on real data: random forest vs a small 1D CNN vs isolation forest | A proper ML results table for the report | 1–2 days after item 1 |

## Not worth it before the review

- An iOS app: double the work for the same demo.
- Car on/off with a relay: hardware, and a safety risk to explain.
- A custom LLM chat about vehicle health: looks flashy but adds nothing measurable.
