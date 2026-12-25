package com.cartelemetry.app

import org.json.JSONObject
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.hypot
import kotlin.math.sqrt

/** One alarm from the car. [at] is phone time in ms. */
data class CarEvent(val key: String, val message: String, val at: Long)

/** Everything the screens show. Null = the car has no reading for it. */
data class CarState(
    val connected: Boolean = false,
    val demo: Boolean = false,
    val address: String = "",
    val vibration: Float? = null,
    val jolt: Float? = null,
    val pitch: Float? = null,
    val roll: Float? = null,
    val fix: Boolean = false,
    val speed: Float? = null,
    val lat: Double? = null,
    val lon: Double? = null,
    val seenAt: Long = 0, // when lat/lon was measured
    val hdop: Float? = null,
    val altitude: Float? = null,
    val satellites: Int = 0,
    val inView: Int = 0,
    val temp: Float? = null,
    val tempLimit: Int = 50,
    val buzzer: Boolean = true,
    val buzzerType: Int = 0,
    val carOn: Boolean = true,
    val receiver: Boolean = true, // RC receiver throttle signal reaches the ESP32
    val score: Int? = null,
    val cause: String = "",
    val severity: List<Float> = listOf(0f, 0f, 0f, 0f),
    val active: Set<String> = emptySet(),
    val motionOk: Boolean = true,
    val oldFirmware: Boolean = false,
)

/** Same order as HEALTH_FAULT_NAMES in health.h. */
val FAULT_NAMES = listOf("Wheel out of balance", "Loose part", "Motor working too hard", "Motor overheating")

/** An alarm the ESP32 still remembers: its running number and how long ago it happened. */
class Remembered(val number: Long, val agoMs: Long, val event: CarEvent)

/** One /data reply. samples = [ms, ax, ay, az, gx, gy, gz] in m/s² and °/s. */
class Reply(val state: CarState, val boot: Long, val lastSeq: Long, val samples: List<FloatArray>, val events: List<Remembered>)

private fun JSONObject.num(key: String): Double? = if (isNull(key)) null else optDouble(key).takeIf { !it.isNaN() }

/** Throws JSONException when the reply isn't from the car. */
fun parseReply(text: String, address: String, now: Long): Reply {
    val d = JSONObject(text)
    val gps = d.getJSONObject("gps")
    val up = d.getLong("up")
    val accelScale = d.getDouble("as").toFloat()
    val gyroScale = d.getDouble("gs").toFloat()
    val raw = d.getJSONArray("s")
    val samples = List(raw.length()) { i ->
        val s = raw.getJSONArray(i)
        FloatArray(7) { k -> s.getDouble(k).toFloat() * (if (k == 0) 1f else if (k < 4) accelScale else gyroScale) }
    }
    val health = d.optJSONObject("health")
    val cfg = d.optJSONObject("cfg")
    val severity = health?.optJSONArray("sev")
    val active = d.optJSONArray("active")
    val log = d.optJSONArray("events")
    val fix = gps.optBoolean("fix")
    val state = CarState(
        connected = true,
        address = address,
        fix = fix,
        speed = if (fix) gps.num("kmph")?.toFloat() else null,
        lat = if (fix) gps.num("lat") else null,
        lon = if (fix) gps.num("lon") else null,
        seenAt = if (fix) now else 0,
        hdop = gps.num("hdop")?.toFloat(),
        altitude = gps.num("alt")?.toFloat(),
        satellites = gps.optInt("sats"),
        inView = gps.optInt("inView"),
        temp = d.num("tempC")?.toFloat(),
        tempLimit = cfg?.optInt("tempLimit", 50) ?: 50,
        buzzer = cfg?.optBoolean("buzzer", true) ?: true,
        buzzerType = cfg?.optInt("buzzerType") ?: 0,
        carOn = cfg?.optBoolean("carOn", true) ?: true,
        receiver = cfg?.optBoolean("rx", true) ?: true,
        score = health?.num("score")?.toInt(),
        cause = health?.optString("cause").orEmpty(),
        severity = List(4) { severity?.optDouble(it, 0.0)?.toFloat() ?: 0f },
        active = List(active?.length() ?: 0) { active!!.getString(it) }.toSet(),
        motionOk = d.optBoolean("mpu", true),
        oldFirmware = health == null,
    )
    val events = List(log?.length() ?: 0) {
        val e = log!!.getJSONObject(it)
        val ago = (up - e.getLong("t")).coerceAtLeast(0)
        Remembered(e.getLong("n"), ago, CarEvent(e.getString("k"), e.getString("m"), now - ago))
    }
    return Reply(state, d.getLong("boot"), d.optLong("s0") + samples.size - 1, samples, events)
}

class Motion(val vibration: Float, val jolt: Float, val pitch: Float, val roll: Float)

/** Vibration (RMS over 1 s), jolt (g, all samples) and tilt (last 0.5 s), the same way as the dashboard. */
fun motion(samples: List<FloatArray>): Motion? {
    if (samples.isEmpty()) return null
    val end = samples.last()[0]
    fun size(s: FloatArray) = sqrt(s[1] * s[1] + s[2] * s[2] + s[3] * s[3])
    val second = samples.filter { it[0] >= end - 1000 }.map(::size)
    val mean = second.average().toFloat()
    val still = samples.filter { it[0] >= end - 500 }
    val x = still.map { it[1] }.average()
    val y = still.map { it[2] }.average()
    val z = still.map { it[3] }.average()
    return Motion(
        vibration = sqrt(second.map { (it - mean) * (it - mean) }.average()).toFloat(),
        jolt = samples.maxOf { abs(size(it) - 9.80665f) } / 9.80665f,
        pitch = Math.toDegrees(atan2(-x, hypot(y, z))).toFloat(),
        roll = Math.toDegrees(atan2(y, z)).toFloat(),
    )
}
