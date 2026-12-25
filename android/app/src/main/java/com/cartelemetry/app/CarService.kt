package com.cartelemetry.app

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.media.AudioManager
import android.media.ToneGenerator
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import android.os.VibrationEffect
import android.os.Vibrator
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

/** Keeps watching the car with the screen off, so alarms still reach the phone. */
class CarService : Service() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private var wake: PowerManager.WakeLock? = null
    private val notifications by lazy { getSystemService(NotificationManager::class.java) }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == STOP) {
            stopSelf()
            return START_NOT_STICKY
        }
        Repo.init(this)
        Account.init(this)
        notifications.createNotificationChannel(NotificationChannel("watch", "Watching the car", NotificationManager.IMPORTANCE_LOW))
        // beep() makes the noise, so the channel itself stays silent.
        notifications.createNotificationChannel(
            NotificationChannel("alarm", "Car alarms", NotificationManager.IMPORTANCE_HIGH).apply {
                setSound(null, null)
                enableVibration(false)
            },
        )
        if (Build.VERSION.SDK_INT >= 29) startForeground(1, watching(), ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
        else startForeground(1, watching())
        if (wake != null) return START_STICKY
        wake = getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "CarTelemetry:watch").apply { acquire() }
        scope.launch { Repo.run(::alarm) }
        return START_STICKY
    }

    private fun open() = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)

    private fun watching(): Notification {
        val stop = PendingIntent.getService(this, 1, Intent(this, CarService::class.java).setAction(STOP), PendingIntent.FLAG_IMMUTABLE)
        return Notification.Builder(this, "watch").setSmallIcon(R.drawable.ic_car)
            .setContentTitle("Watching your car").setContentText("Alarms will sound on this phone")
            .setContentIntent(open()).setOngoing(true)
            .addAction(Notification.Action.Builder(null, "Stop", stop).build())
            .build()
    }

    private fun alarm(e: CarEvent) {
        notifications.notify(
            100 + e.key.hashCode(),
            Notification.Builder(this, "alarm").setSmallIcon(R.drawable.ic_car)
                .setContentTitle(alarmTitle(e.key)).setContentText(e.message)
                .setStyle(Notification.BigTextStyle().bigText(e.message))
                .setWhen(e.at).setShowWhen(true).setAutoCancel(true).setContentIntent(open()).build(),
        )
        if (Repo.phoneSound) scope.launch { beep(this@CarService) }
    }

    override fun onDestroy() {
        scope.cancel()
        wake?.release()
        Repo.state.update { it.copy(connected = false, active = emptySet()) }
        super.onDestroy()
    }

    companion object {
        private const val STOP = "stop"
        private val beeping = Mutex()

        fun start(context: Context) {
            context.startForegroundService(Intent(context, CarService::class.java))
        }

        /** Three beeps at alarm volume (they sound even when the phone is on silent) and a vibration. */
        suspend fun beep(context: Context) = beeping.withLock {
            context.getSystemService(Vibrator::class.java)?.vibrate(VibrationEffect.createWaveform(longArrayOf(0, 400, 150, 400), -1))
            val tone = try {
                ToneGenerator(AudioManager.STREAM_ALARM, 100)
            } catch (e: RuntimeException) { return@withLock } // no free audio track
            try {
                repeat(3) {
                    tone.startTone(ToneGenerator.TONE_DTMF_A, 200)
                    delay(350)
                }
            } finally { tone.release() }
        }
    }
}

fun alarmTitle(key: String) = when (key) {
    "accident" -> "Possible accident"
    "rollover" -> "Car rolled over"
    "overspeed" -> "Overspeeding"
    "surge" -> "Sudden speed-up"
    "brake" -> "Hard braking"
    "temp" -> "Too hot"
    "temprise" -> "Heating up fast"
    "health" -> "Vehicle health low"
    else -> "Car alarm"
}
