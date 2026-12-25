# WrenchWise Android app

Open this `android` folder in Android Studio and press Run. Or build from a terminal:

```
gradlew.bat assembleDebug
```

The APK is written to `app/build/outputs/apk/debug/app-debug.apk`. It needs Android 8 or newer.

## Connecting to the car

Turn on the phone's hotspot (the one in `secrets.h`) and switch the car on, or join the `CarTelemetry`
WiFi. The app finds the car by itself. **Settings > Demo mode** shows made-up data without a car.

## What it does

- **Home:** car on/off, speed, health score, temperature, tilt, and a satellite map with the car's position
  and track, or its last known place when it's offline.
- **Health:** score out of 100, the likely fault, and a temperature chart. The model was trained on
  synthetic data; see `../ml/health_report.md`.
- **Alarms:** history, plus a notification, beeps and vibration for each new alarm, even with the screen
  off. "Stop" in the notification ends this until the app is opened again.
- **Car on/off:** off makes the ESP32 hold the motor at "stop"; steering still works. See the main README for wiring.

## Google sign-in (optional)

Without this the app works, and alarms are kept on the phone only.

1. At console.firebase.google.com, create a project and add an Android app named `com.cartelemetry.app`.
   Give it your debug SHA-1, which `gradlew.bat signingReport` prints.
2. Turn on **Authentication > Sign-in method > Google**.
3. Create a **Firestore** database with these rules, so each person can only read their own data:

   ```
   rules_version = '2';
   service cloud.firestore {
     match /databases/{database}/documents {
       match /users/{uid}/{document=**} {
         allow read, write: if request.auth != null && request.auth.uid == uid;
       }
     }
   }
   ```
4. Download `google-services.json` into `android/app/` and build again. Git ignores this file.
