# 1-minute technical demo: script and shot list

Film on a phone in landscape. Keep each shot short and steady. Record the voice-over separately, or speak while filming.
Total: 60 seconds.

| Time | Shot (what the camera shows) | Voice-over |
|---|---|---|
| 0:00–0:05 | Title card: "Vehicle Health Decision Engine: 1-minute demo", with the four names | "This is our vehicle health decision engine." |
| 0:05–0:13 | Close-up of the unit on the car or RC car: board, motion sensor, GPS antenna, temperature probe | "One small board reads motion, GPS and temperature, and records every run." |
| 0:13–0:21 | Power on. The phone joins the board's WiFi. The app's Live tab shows speed, vibration and tilt | "It sends live data to a phone, with no internet needed." |
| 0:21–0:29 | Drive over one bump. The vibration chart spikes, then settles. No alert | "A single bump is not a fault, so there's no alarm." |
| 0:29–0:39 | Add the fault (weight on one wheel, or a loosened part) and drive. The health score drops, "Check soon: loose part" appears, and the buzzer and phone alert go off | "A fault that lasts is caught and named." |
| 0:39–0:50 | Laptop screen: fleet dashboard. Vehicles are sorted worst first, V09 shows **High Priority** with its reason in words, and the chart shows the expected band | "For the fleet manager: one list, worst vehicle first, with the reason." |
| 0:50–0:56 | Unplug the board's power. The vehicle turns to **DATA UNAVAILABLE**, not green | "No data never shows as healthy." |
| 0:56–1:00 | End card: "Fleet results are simulated (30 vehicles × 10 scenarios). Technical advisor: [Expert name]" | "Thank you." |

## Before filming: the fleet dashboard

In the project folder (see README):

```powershell
.venv\Scripts\activate
uvicorn backend.main:app --reload
```

Then open http://127.0.0.1:8000 and record the screen with Windows + Alt + R (Xbox Game Bar), or with the Snipping Tool's video mode.

## Honesty rules for the video

- Say "simulated" whenever the fleet dashboard numbers appear.
- If the phone app is in demo mode, say so on screen, as your existing clip does.
- Only show the expert's name once they have agreed to be named.
