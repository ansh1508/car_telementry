package com.cartelemetry.app

import android.content.Context
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withPermit
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject
import java.io.IOException
import java.net.HttpURLConnection
import java.net.Inet4Address
import java.net.NetworkInterface
import java.net.URL
import kotlin.math.cos
import kotlin.math.hypot

/** Chart data, oldest first. */
class Series(val temperature: List<Float> = emptyList())

private const val CAR_WIFI = "192.168.4.1" // the car's address on its own WiFi

/** Finds the car, reads it five times a second and keeps the alarm history. Lives as long as the app. */
object Repo {
    val state = MutableStateFlow(CarState())
    val series = MutableStateFlow(Series())
    val track = MutableStateFlow<List<Pair<Double, Double>>>(emptyList())
    val history = MutableStateFlow<List<CarEvent>>(emptyList())
    val searching = MutableStateFlow(false)

    private const val HISTORY_MAX = 300
    private lateinit var app: Context
    private val prefs by lazy { app.getSharedPreferences("car", Context.MODE_PRIVATE) }
    @Volatile private var wifi: Network? = null
    @Volatile private var samples: List<FloatArray> = emptyList()
    @Volatile private var since = -1L
    private var lastSeries = 0L
    private var lastSaved = 0L

    var demo: Boolean
        get() = prefs.getBoolean("demo", false)
        set(v) { prefs.edit().putBoolean("demo", v).apply(); reset() }
    var manualAddress: String
        get() = prefs.getString("address", "")!!
        set(v) {
            prefs.edit().putString("address", v.trim().removePrefix("http://").trimEnd('/')).remove("last").apply()
            reset()
        }
    var phoneSound: Boolean
        get() = prefs.getBoolean("sound", true)
        set(v) = prefs.edit().putBoolean("sound", v).apply()
    var skippedLogin: Boolean
        get() = prefs.getBoolean("skippedLogin", false)
        set(v) = prefs.edit().putBoolean("skippedLogin", v).apply()

    fun init(context: Context) {
        if (::app.isInitialized) return
        app = context.applicationContext
        history.value = try {
            val a = JSONArray(prefs.getString("history", "[]"))
            List(a.length()) { i -> a.getJSONObject(i).run { CarEvent(getString("k"), getString("m"), getLong("t")) } }
        } catch (e: JSONException) { emptyList() }
        state.value = withLastPosition(CarState())
        // The car's own WiFi has no internet, so Android sends traffic over mobile data instead. Holding
        // that WiFi lets us reach the car through it while the map still loads over mobile data.
        app.getSystemService(ConnectivityManager::class.java).requestNetwork(
            NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI)
                .removeCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET).build(),
            object : ConnectivityManager.NetworkCallback() {
                override fun onAvailable(network: Network) { wifi = network }
                override fun onLost(network: Network) { if (wifi == network) wifi = null }
            },
        )
    }

    private fun reset() {
        samples = emptyList()
        since = -1
        series.value = Series()
        track.value = emptyList()
        state.value = withLastPosition(CarState())
    }

    private fun withLastPosition(s: CarState): CarState {
        val p = prefs.getString("pos", null)?.split(",") ?: return s
        return if (p.size == 3) s.copy(lat = p[0].toDoubleOrNull(), lon = p[1].toDoubleOrNull(), seenAt = p[2].toLongOrNull() ?: 0) else s
    }

    /** Runs until cancelled. [onAlarm] is called for each new alarm. */
    suspend fun run(onAlarm: (CarEvent) -> Unit): Unit = withContext(Dispatchers.IO) {
        while (true) {
            try {
                if (demo) {
                    demoStep(onAlarm)
                    delay(200)
                } else {
                    val address = prefs.getString("last", null) ?: find()
                    if (address == null) delay(2000) else poll(address, onAlarm)
                }
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                delay(1000)
            }
        }
    }

    private suspend fun poll(address: String, onAlarm: (CarEvent) -> Unit) {
        prefs.edit().putString("last", address).apply()
        var fails = 0
        // "last" is cleared when the user types another address
        while (!demo && prefs.getString("last", null) == address) {
            try {
                val reply = parseReply(request(address, "/data?since=$since", 2500), address, System.currentTimeMillis())
                if (demo) return
                fails = 0
                accept(reply, onAlarm)
                delay(200)
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                fails++
                if (fails >= 3) state.update { it.copy(connected = false, active = emptySet()) }
                if (fails >= 5) { // the hotspot may have given the car a new address: search again
                    prefs.edit().remove("last").apply()
                    return
                }
                delay(500)
            }
        }
    }

    private fun accept(r: Reply, onAlarm: (CarEvent) -> Unit) {
        if (r.boot != prefs.getLong("boot", -1)) { // the car restarted: its clock and alarm numbers start over
            samples = emptyList()
            prefs.edit().putLong("boot", r.boot).putLong("seen", 0).apply()
        }
        since = r.lastSeq
        val all = samples + r.samples
        val end = all.lastOrNull()?.get(0) ?: 0f
        samples = all.filter { it[0] >= end - 10_000 && it[0] <= end }
        show(r.state)
        val seen = prefs.getLong("seen", 0)
        val fresh = r.events.filter { it.number > seen }
        if (fresh.isEmpty()) return
        prefs.edit().putLong("seen", fresh.last().number).apply()
        for (e in fresh) {
            record(e.event)
            if (e.agoMs < 15_000) onAlarm(e.event) // older ones go to the history without a noise
        }
    }

    private fun show(s: CarState) {
        val m = if (s.motionOk) motion(samples) else null
        var next = s.copy(vibration = m?.vibration, jolt = m?.jolt, pitch = m?.pitch, roll = m?.roll)
        val lat = next.lat
        val lon = next.lon
        if (lat == null || lon == null) {
            val old = state.value
            next = next.copy(lat = old.lat, lon = old.lon, seenAt = old.seenAt)
        } else {
            extendTrack(lat, lon, next.speed ?: 0f, next.hdop ?: 1f)
            if (!s.demo && next.seenAt - lastSaved > 5000) {
                lastSaved = next.seenAt
                prefs.edit().putString("pos", "$lat,$lon,${next.seenAt}").apply()
            }
        }
        state.value = next
        val now = System.currentTimeMillis()
        if (s.temp != null && now - lastSeries >= 1000) {
            lastSeries = now
            series.value = Series((series.value.temperature + s.temp).takeLast(600))
        }
    }

    // A still GPS wanders by metres, so only extend the track when really moving.
    private fun extendTrack(lat: Double, lon: Double, speed: Float, hdop: Float) {
        val p = track.value.lastOrNull()
        if (p != null) {
            val step = hypot((lon - p.second) * cos(Math.toRadians(p.first)) * 111320, (lat - p.first) * 110540)
            if (speed < 2 || step < maxOf(3f, 2.5f * hdop)) return
        }
        track.update { (it + (lat to lon)).takeLast(3000) }
    }

    private fun record(e: CarEvent) {
        history.update { (listOf(e) + it).take(HISTORY_MAX) }
        saveHistory()
        if (!demo) Account.upload(e)
    }

    fun merge(cloud: List<CarEvent>) {
        history.update { (it + cloud).distinct().sortedByDescending(CarEvent::at).take(HISTORY_MAX) }
        saveHistory()
    }

    fun clearHistory() {
        history.value = emptyList()
        saveHistory()
    }

    private fun saveHistory() {
        val a = JSONArray()
        history.value.forEach { a.put(JSONObject().put("k", it.key).put("m", it.message).put("t", it.at)) }
        prefs.edit().putString("history", a.toString()).apply()
    }

    /** Sends a setting (see applyCommand in car_telemetry.ino). Returns false when the car didn't take it. */
    suspend fun command(c: String): Boolean = withContext(Dispatchers.IO) {
        if (demo) return@withContext Demo.command(c)
        val s = state.value
        if (!s.connected) return@withContext false
        try {
            request(s.address, "/config?c=$c", 3000, post = true)
            true
        } catch (e: IOException) { false }
    }

    // ---- finding the car ----

    private suspend fun find(): String? {
        searching.value = true
        try {
            val manual = manualAddress
            if (manual.isNotEmpty()) return manual.takeIf { isCar(it, 2500) }
            if (isCar(CAR_WIFI, 1500)) return CAR_WIFI
            // Phone hotspot (or a shared WiFi): try every address next to ours.
            val gate = Semaphore(48)
            for (prefix in localPrefixes()) {
                val found = coroutineScope {
                    (1..254).map { i -> async { gate.withPermit { "$prefix.$i".takeIf { isCar(it, 900) } } } }.awaitAll()
                }.firstNotNullOfOrNull { it }
                if (found != null) return found
            }
            return null
        } finally { searching.value = false }
    }

    // Skips mobile data (rmnet, ccmni): the car is never there.
    private fun localPrefixes(): List<String> = NetworkInterface.getNetworkInterfaces().toList()
        .filter { it.isUp && !it.isLoopback && !it.isPointToPoint && !it.name.startsWith("rmnet") && !it.name.startsWith("ccmni") }
        .flatMap { it.interfaceAddresses }
        .filter { it.address is Inet4Address && it.address.isSiteLocalAddress && it.networkPrefixLength >= 20 }
        .map { it.address.hostAddress!!.substringBeforeLast('.') }.distinct()

    private fun isCar(address: String, timeout: Int) = try {
        parseReply(request(address, "/data", timeout), address, 0)
        true
    } catch (e: IOException) { false } catch (e: JSONException) { false }

    private fun request(address: String, path: String, timeout: Int, post: Boolean = false): String {
        val url = URL("http://$address$path")
        val viaCarWifi = wifi.takeIf { address == CAR_WIFI }
        val c = (viaCarWifi?.openConnection(url) ?: url.openConnection()) as HttpURLConnection
        try {
            c.connectTimeout = timeout
            c.readTimeout = timeout
            c.instanceFollowRedirects = false
            if (post) {
                c.requestMethod = "POST"
                c.doOutput = true
                c.setFixedLengthStreamingMode(0)
                c.outputStream.close()
            }
            if (c.responseCode != 200) throw IOException("HTTP ${c.responseCode}")
            return c.inputStream.bufferedReader().readText()
        } finally { c.disconnect() }
    }

    // ---- demo ----

    private fun demoStep(onAlarm: (CarEvent) -> Unit) {
        val now = System.currentTimeMillis()
        val (s, alarms) = Demo.state(now)
        samples = Demo.samples(now)
        show(s)
        for (e in alarms) {
            record(e)
            onAlarm(e)
        }
        if (!demo) reset() // switched off while this step ran
    }
}
