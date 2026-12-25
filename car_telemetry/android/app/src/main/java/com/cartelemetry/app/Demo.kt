package com.cartelemetry.app

import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.sin
import kotlin.random.Random

/** A made-up car for showing the app without the hardware: a 2 minute loop where a wheel fault and heat build up. */
object Demo {
    private const val LOOP = 120f
    private var start = 0L
    private var active = emptySet<String>()
    private var tempLimit = 50
    private var buzzer = true
    private var buzzerType = 0
    private var carOn = true

    private fun seconds(now: Long): Float {
        if (start == 0L) start = now
        return (now - start) % (LOOP * 1000).toLong() / 1000f
    }

    // 0 while healthy, rising to 1 in the second half of the loop
    private fun fault(t: Float) = ((t - 45) / 60).coerceIn(0f, 1f)

    fun command(c: String): Boolean {
        when (c[0]) {
            't' -> tempLimit = c.drop(1).toInt()
            'b' -> buzzer = c[1] == '1'
            'i' -> buzzerType = c[1].digitToInt()
            'p' -> carOn = c[1] == '1'
        }
        return true
    }

    /** Ten seconds at 50 Hz, ending now. */
    fun samples(now: Long): List<FloatArray> {
        val shake = 0.6f + 2f * fault(seconds(now))
        return List(500) { i ->
            val slot = now / 20 - 499 + i
            val p = slot % 50_000 / 50f
            val r = Random(slot)
            fun n() = r.nextFloat() - .5f
            floatArrayOf(
                i * 20f, 0.4f * sin(2 * p) + n(), 0.3f * cos(3 * p) + n(), 9.8f + shake * sin(2 * PI.toFloat() * 7 * p) + n(),
                8 * sin(p) + 6 * n(), 6 * n(), 5 * n(),
            )
        }
    }

    /** The car now, plus the alarms that started since the last call. */
    fun state(now: Long): Pair<CarState, List<CarEvent>> {
        val t = seconds(now)
        val f = fault(t)
        val speed = 6.5f + 1.5f * sin(t / 5) + if (t in 30f..38f) 5f else 0f
        val temp = 34 + 22 * f + 0.3f * sin(t)
        val score = (97 - 62 * f).toInt()
        val angle = 2 * PI * t / LOOP
        val on = buildSet {
            if (speed > 10) add("overspeed")
            if (temp >= tempLimit) add("temp")
            if (score < 50) add("health")
        }
        val events = (on - active).map {
            val message = when (it) {
                "overspeed" -> "Overspeeding: ${speed.toInt()} km/h (limit 10 km/h)"
                "temp" -> "Too hot: ${temp.toInt()} C (limit $tempLimit C)"
                else -> "Vehicle health low: $score/100, ${FAULT_NAMES[0]}"
            }
            CarEvent(it, "$message (demo)", now)
        }
        active = on
        return CarState(
            connected = true, demo = true, address = "demo", fix = true, speed = speed,
            lat = 28.6129 + 0.0006 * sin(angle), lon = 77.2295 + 0.0009 * cos(angle), seenAt = now,
            hdop = 0.9f, altitude = 216f, satellites = 9, inView = 12, temp = temp, tempLimit = tempLimit,
            buzzer = buzzer, buzzerType = buzzerType, carOn = carOn, score = score, cause = if (score < 80) FAULT_NAMES[0] else "",
            severity = listOf(0.03f + 0.62f * f, 0.02f + 0.1f * f, 0.02f, 0.02f + 0.2f * f), active = on,
        ) to events
    }
}
