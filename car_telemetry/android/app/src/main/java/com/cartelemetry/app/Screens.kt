package com.cartelemetry.app

import android.content.Intent
import android.net.Uri
import android.text.format.DateUtils
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import kotlinx.coroutines.launch
import org.osmdroid.config.Configuration
import org.osmdroid.tileprovider.tilesource.OnlineTileSourceBase
import org.osmdroid.util.GeoPoint
import org.osmdroid.util.MapTileIndex
import org.osmdroid.views.CustomZoomButtonsController
import org.osmdroid.views.MapView
import org.osmdroid.views.overlay.Marker
import org.osmdroid.views.overlay.Polyline
import java.util.Locale

private val Good @Composable get() = if (isSystemInDarkTheme()) Color(0xFF3CC47C) else Color(0xFF16794A)
private val Warn @Composable get() = if (isSystemInDarkTheme()) Color(0xFFE3A33C) else Color(0xFF9A5800)
private val Bad @Composable get() = MaterialTheme.colorScheme.error
private val Muted @Composable get() = MaterialTheme.colorScheme.onSurfaceVariant

@Composable
private fun scoreColor(score: Int?) = when {
    score == null -> Muted
    score >= 80 -> Good
    score >= 50 -> Warn
    else -> Bad
}

private fun scoreWord(s: CarState) = when {
    s.score == null -> "Drive for 10 s to get a score"
    s.score >= 80 -> "Good"
    s.score >= 50 -> "Check soon: ${s.cause}"
    else -> "Needs repair: ${s.cause}"
}

private fun Float?.show(digits: Int) = if (this == null) "–" else String.format(Locale.US, "%.${digits}f", this).let { if (it == "-0") "0" else it }

private fun ago(at: Long) = DateUtils.getRelativeTimeSpanString(at, System.currentTimeMillis(), DateUtils.SECOND_IN_MILLIS).toString()

@Composable
private fun CardBox(modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) {
    Surface(modifier, shape = RoundedCornerShape(14.dp), color = MaterialTheme.colorScheme.surfaceContainer) {
        Column(Modifier.padding(14.dp), content = content)
    }
}

@Composable
private fun Screen(content: @Composable ColumnScope.() -> Unit) {
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp), content = content)
}

/** Connection line, and a banner while any alarm is on. */
@Composable
fun StatusBar(s: CarState) {
    val searching by Repo.searching.collectAsState()
    Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Box(Modifier.size(10.dp).clip(CircleShape).background(if (s.demo) Warn else if (s.connected) Good else Bad))
        Text(
            if (s.demo) "DEMO: made-up data, no car connected" else if (s.connected) "Live · ${s.address}"
            else if (searching) "Looking for the car…" else "Car not connected",
            fontWeight = FontWeight.SemiBold,
        )
    }
    if (s.active.isNotEmpty()) {
        Surface(Modifier.fillMaxWidth().padding(horizontal = 12.dp), shape = RoundedCornerShape(10.dp), color = MaterialTheme.colorScheme.error) {
            Text("⚠ " + s.active.joinToString(" · ", transform = ::alarmTitle), Modifier.padding(12.dp),
                color = if (isSystemInDarkTheme()) Color.Black else Color.White, fontWeight = FontWeight.Bold)
        }
    }
}

// ---------------- Home ----------------

@Composable
fun HomeScreen(s: CarState) {
    Screen {
        if (s.connected && s.oldFirmware) Text("The car runs older firmware: no alarms or health score until it's updated.", color = Warn)
        if (s.connected && !s.motionOk) Text("The motion sensor (MPU6050) isn't responding. Check its wiring.", color = Bad)
        PowerCard(s)
        Pair2(
            { Tile("Speed", s.speed.show(1), "km/h", if (s.fix) "${s.satellites} satellites" else "waiting for GPS", it, "overspeed" in s.active) },
            { Tile("Vehicle health", s.score?.toString() ?: "–", "/100", scoreWord(s), it, color = scoreColor(s.score)) },
        )
        Pair2(
            { Tile("Temperature", s.temp.show(1), "°C", if (s.temp == null) "probe not found" else "alarm at ${s.tempLimit} °C", it,
                "temp" in s.active || "temprise" in s.active) },
            { Tile("Tilt", if (s.pitch == null) "–" else "${s.pitch.show(0)}° / ${s.roll.show(0)}°", "", "pitch / roll", it, "rollover" in s.active) },
        )
        MapCard(s)
    }
}

@Composable
private fun Pair2(a: @Composable (Modifier) -> Unit, b: @Composable (Modifier) -> Unit) {
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) { a(Modifier.weight(1f)); b(Modifier.weight(1f)) }
}

@Composable
private fun Tile(label: String, value: String, unit: String, note: String, modifier: Modifier, alarm: Boolean = false, color: Color? = null) {
    CardBox(modifier) {
        Text(label, style = MaterialTheme.typography.labelMedium, color = Muted)
        Row(verticalAlignment = Alignment.Bottom) {
            Text(value, fontSize = 28.sp, fontWeight = FontWeight.Bold, maxLines = 1,
                color = if (alarm) Bad else color ?: MaterialTheme.colorScheme.onSurface)
            if (unit.isNotEmpty() && value != "–") Text(" $unit", Modifier.padding(bottom = 5.dp), color = Muted, style = MaterialTheme.typography.bodySmall)
        }
        Text(note, style = MaterialTheme.typography.bodySmall, color = Muted, minLines = 2, maxLines = 2)
    }
}

// Off = the ESP32 holds the ESC at "stop", so the motor can't run. Steering still works.
@Composable
private fun PowerCard(s: CarState) {
    val scope = rememberCoroutineScope()
    var ask by remember { mutableStateOf(false) }
    var note by remember { mutableStateOf("") }
    fun send(on: Boolean) { scope.launch { note = if (Repo.command(if (on) "p1" else "p0")) "" else "The car didn't answer. Nothing was changed." } }
    CardBox(Modifier.fillMaxWidth()) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(if (!s.connected) "Car on/off" else if (s.carOn) "Car is ON" else "Car is OFF", fontWeight = FontWeight.Bold,
                    color = if (s.connected && s.carOn) Good else Muted)
                val problem = note.ifEmpty { if (s.connected && !s.receiver) "No signal from the RC receiver: the motor stays stopped" else "" }
                if (problem.isNotEmpty()) Text(problem, style = MaterialTheme.typography.bodySmall, color = Warn)
            }
            Switch(s.carOn, { if (it) send(true) else ask = true }, enabled = s.connected)
        }
    }
    if (ask) AlertDialog(
        onDismissRequest = { ask = false },
        title = { Text("Turn the car off?") },
        text = { Text("The motor stops at once. Steering keeps working.") },
        confirmButton = { TextButton({ send(false); ask = false }) { Text("Turn off") } },
        dismissButton = { TextButton({ ask = false }) { Text("Cancel") } },
    )
}

/** [slots] > 0 keeps the newest value at the right edge while the chart fills up. */
@Composable
private fun ChartCard(title: String, lines: List<List<Float>>, colors: List<Color>, slots: Int, minSpan: Float, limit: Float? = null) {
    val all = lines.flatten() + listOfNotNull(limit)
    val low = all.minOrNull() ?: 0f
    val high = all.maxOrNull() ?: 0f
    val span = maxOf(high - low, minSpan) * 1.1f
    val bottom = (low + high) / 2 - span / 2
    val grid = MaterialTheme.colorScheme.outlineVariant
    val limitColor = Bad
    CardBox(Modifier.fillMaxWidth()) {
        Text(title, style = MaterialTheme.typography.labelLarge)
        if (lines.all { it.size < 2 }) {
            Box(Modifier.fillMaxWidth().height(110.dp), Alignment.Center) { Text("No data yet", color = Muted) }
        } else {
            Text(high.show(1), style = MaterialTheme.typography.labelSmall, color = Muted)
            Canvas(Modifier.fillMaxWidth().height(110.dp).padding(vertical = 2.dp)) {
                fun y(v: Float) = size.height * (1 - (v - bottom) / span)
                for (i in 0..3) drawLine(grid, Offset(0f, size.height * i / 3), Offset(size.width, size.height * i / 3))
                if (limit != null) drawLine(limitColor, Offset(0f, y(limit)), Offset(size.width, y(limit)), 1.5.dp.toPx())
                lines.forEachIndexed { k, line ->
                    val n = maxOf(slots, line.size)
                    val path = Path()
                    line.forEachIndexed { i, v ->
                        val x = size.width * (n - line.size + i) / (n - 1f)
                        if (i == 0) path.moveTo(x, y(v)) else path.lineTo(x, y(v))
                    }
                    drawPath(path, colors[k], style = Stroke(1.5.dp.toPx(), join = StrokeJoin.Round))
                }
            }
            Text(low.show(1), style = MaterialTheme.typography.labelSmall, color = Muted)
        }
    }
}

// ---------------- Map ----------------

private val Satellite = object : OnlineTileSourceBase("EsriWorldImagery", 0, 19, 256, "",
    arrayOf("https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/")) {
    override fun getTileURLString(index: Long) = baseUrl + MapTileIndex.getZoom(index) + "/" + MapTileIndex.getY(index) + "/" + MapTileIndex.getX(index)
}

@Composable
private fun MapCard(s: CarState) {
    val context = LocalContext.current
    val track by Repo.track.collectAsState()
    var follow by remember { mutableStateOf(true) }
    val map = remember {
        Configuration.getInstance().userAgentValue = context.packageName
        MapView(context).apply {
            setTileSource(Satellite)
            setMultiTouchControls(true)
            zoomController.setVisibility(CustomZoomButtonsController.Visibility.NEVER)
            minZoomLevel = 3.0
            maxZoomLevel = 21.0
            // Dragging on the map moves the map, not the page around it.
            setOnTouchListener { v, _ -> v.parent.requestDisallowInterceptTouchEvent(true); false }
            controller.setZoom(5.0)
            controller.setCenter(GeoPoint(22.0, 79.0))
        }
    }
    val line = remember { Polyline(map).apply { outlinePaint.color = 0xFFFFD400.toInt(); outlinePaint.strokeWidth = 10f; isEnabled = true } }
    val car = remember {
        Marker(map).apply {
            icon = context.getDrawable(R.drawable.ic_car)!!.mutate()
            setAnchor(Marker.ANCHOR_CENTER, Marker.ANCHOR_CENTER)
        }
    }
    DisposableEffect(map) {
        map.onResume()
        onDispose { map.onPause(); map.onDetach() }
    }
    val live = s.fix && s.connected
    val marker = if (live) Color(0xFF4DA3FF) else Color.LightGray
    CardBox(Modifier.fillMaxWidth()) {
        Box(Modifier.fillMaxWidth().height(300.dp).clip(RoundedCornerShape(10.dp))) {
            AndroidView({ map }, Modifier.fillMaxSize()) { m ->
                val lat = s.lat
                val lon = s.lon
                if (lat != null && lon != null) {
                    val here = GeoPoint(lat, lon)
                    val first = car !in m.overlays
                    if (first) { m.overlays.add(line); m.overlays.add(car); m.controller.setZoom(18.0) }
                    car.position = here
                    car.icon?.setTint(marker.toArgb())
                    line.setPoints(track.map { GeoPoint(it.first, it.second) })
                    if (first || follow) m.controller.setCenter(here)
                    m.invalidate()
                }
            }
            Text("Imagery © Esri, Maxar, Earthstar Geographics", Modifier.align(Alignment.BottomEnd).background(Color(0x99000000)).padding(4.dp),
                color = Color.White, fontSize = 10.sp)
        }
        Column(Modifier.padding(top = 10.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            if (s.lat == null || s.lon == null) Text("Car location unknown: waiting for the first GPS fix. Take the car outdoors.", color = Muted)
            else {
                Text(if (live) "Live position · ${s.speed.show(1)} km/h · ±${(2.5f * (s.hdop ?: 2f)).show(0)} m" else "Last seen ${ago(s.seenAt)}",
                    fontWeight = FontWeight.Bold)
                Text(String.format(Locale.US, "%.6f, %.6f", s.lat, s.lon) + " · ${s.satellites} of ${s.inView} satellites" +
                    (s.altitude?.let { " · ${it.show(0)} m up" } ?: ""), color = Muted, style = MaterialTheme.typography.bodySmall)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button({ follow = !follow }) { Text(if (follow) "Following" else "Follow car") }
                    OutlinedButton({
                        val at = "${s.lat},${s.lon}"
                        context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://www.google.com/maps?q=$at")))
                    }) { Text("Open in Google Maps") }
                }
            }
        }
    }
}

// ---------------- Health ----------------

@Composable
fun HealthScreen(s: CarState) {
    val series by Repo.series.collectAsState()
    val color = scoreColor(s.score)
    val rail = MaterialTheme.colorScheme.outlineVariant
    Screen {
        CardBox(Modifier.fillMaxWidth()) {
            Box(Modifier.fillMaxWidth().padding(8.dp), Alignment.Center) {
                Canvas(Modifier.size(190.dp)) {
                    val w = 16.dp.toPx()
                    val box = Size(size.width - w, size.height - w)
                    drawArc(rail, 135f, 270f, false, Offset(w / 2, w / 2), box, style = Stroke(w, cap = StrokeCap.Round))
                    if (s.score != null) drawArc(color, 135f, 270f * s.score / 100, false, Offset(w / 2, w / 2), box, style = Stroke(w, cap = StrokeCap.Round))
                }
                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    Text(s.score?.toString() ?: "–", fontSize = 52.sp, fontWeight = FontWeight.Bold, color = color)
                    Text("out of 100", color = Muted)
                }
            }
            Text(scoreWord(s), Modifier.align(Alignment.CenterHorizontally), fontWeight = FontWeight.Bold, color = color)
        }
        CardBox(Modifier.fillMaxWidth()) {
            Text("What the model sees", fontWeight = FontWeight.Bold)
            FAULT_NAMES.forEachIndexed { i, name ->
                val v = if (s.score == null) 0f else s.severity[i].coerceIn(0f, 1f)
                Row(Modifier.padding(top = 10.dp)) {
                    Text(name, Modifier.weight(1f))
                    Text(if (s.score == null) "–" else if (i == 3 && s.temp == null) "no probe" else "${(v * 100).toInt()}%", color = Muted)
                }
                LinearProgressIndicator({ v }, Modifier.fillMaxWidth().padding(top = 4.dp), color = if (v > .5f) Bad else if (v > .2f) Warn else Good, trackColor = rail)
            }
            Text("The AI model was trained on simulated driving, not on this car yet. Use it as a demo, not as a safety check.",
                Modifier.padding(top = 12.dp), style = MaterialTheme.typography.bodySmall, color = Muted)
        }
        ChartCard("Temperature (°C), last 10 min. Red line = alarm", listOf(series.temperature), listOf(MaterialTheme.colorScheme.primary), 120, 5f,
            limit = s.tempLimit.toFloat())
    }
}

// ---------------- Alarms ----------------

@Composable
fun AlarmsScreen() {
    val history by Repo.history.collectAsState()
    var ask by remember { mutableStateOf(false) }
    if (history.isEmpty()) {
        Box(Modifier.fillMaxSize(), Alignment.Center) { Text("No alarms yet", color = Muted) }
        return
    }
    LazyColumn(Modifier.fillMaxSize().padding(horizontal = 12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        item {
            Row(Modifier.fillMaxWidth().padding(top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                Text("${history.size} alarms", Modifier.weight(1f), color = Muted)
                TextButton({ ask = true }) { Text("Clear") }
            }
        }
        items(history) { e ->
            CardBox(Modifier.fillMaxWidth()) {
                Row {
                    Text(alarmTitle(e.key), Modifier.weight(1f), fontWeight = FontWeight.Bold)
                    Text(ago(e.at), color = Muted, style = MaterialTheme.typography.bodySmall)
                }
                Text(e.message, color = Muted)
            }
        }
    }
    if (ask) AlertDialog(
        onDismissRequest = { ask = false },
        title = { Text("Clear the alarm history?") },
        text = { Text("This removes it from this phone and can't be undone.") },
        confirmButton = { TextButton({ Repo.clearHistory(); ask = false }) { Text("Clear") } },
        dismissButton = { TextButton({ ask = false }) { Text("Cancel") } },
    )
}

// ---------------- Settings ----------------

@Composable
fun SettingsScreen(s: CarState, user: String?, onLeave: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var limit by rememberSaveable { mutableStateOf("") }
    var address by rememberSaveable { mutableStateOf(Repo.manualAddress) }
    var sound by remember { mutableStateOf(Repo.phoneSound) }
    var demo by remember { mutableStateOf(Repo.demo) }
    var note by remember { mutableStateOf("") }
    fun send(c: String, ok: String) { scope.launch { note = if (Repo.command(c)) ok else "The car didn't answer. Nothing was changed." } }

    Screen {
        CardBox(Modifier.fillMaxWidth()) {
            Text("Car alarms", fontWeight = FontWeight.Bold)
            Row(Modifier.padding(top = 8.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                OutlinedTextField(limit, { limit = it.filter(Char::isDigit).take(3) }, Modifier.weight(1f), singleLine = true,
                    label = { Text("Temperature limit, now ${s.tempLimit} °C") }, keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number))
                Button({ send("t$limit", "Temperature alarm set to $limit °C."); limit = "" },
                    enabled = s.connected && limit.toIntOrNull() in 20..120) { Text("Set") }
            }
            Toggle("Buzzer on the car", s.buzzer, s.connected) { send(if (it) "b1" else "b0", if (it) "Buzzer on." else "Buzzer off.") }
            Toggle("Beep and vibrate on this phone", sound) { sound = it; Repo.phoneSound = it }
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedButton({ send("x", "The buzzer should beep three times.") }, enabled = s.connected) { Text("Test buzzer") }
                OutlinedButton({ scope.launch { CarService.beep(context) } }) { Text("Test phone") }
            }
            TextButton({ send("i${(s.buzzerType + 1) % 3}", "Buzzer type changed. It should beep three times; if not, press again.") }, enabled = s.connected) { Text("Buzzer silent or never stops? Change its type") }
            if (note.isNotEmpty()) Text(note, color = Muted)
        }
        CardBox(Modifier.fillMaxWidth()) {
            Text("Connection", fontWeight = FontWeight.Bold)
            OutlinedTextField(address, { address = it }, Modifier.fillMaxWidth().padding(top = 8.dp), singleLine = true,
                label = { Text("Car address (empty = find it)") }, keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri))
            TextButton({ Repo.manualAddress = address; note = "" }) { Text("Save address") }
            Toggle("Demo mode (made-up data)", demo) { demo = it; Repo.demo = it }
        }
        CardBox(Modifier.fillMaxWidth()) {
            Text("Account", fontWeight = FontWeight.Bold)
            Text(user?.let { "Signed in as $it. Alarms are saved to your account." } ?: "Not signed in. Alarms are saved on this phone only.", color = Muted)
            TextButton(onLeave) { Text(if (user != null) "Sign out" else "Go to sign-in") }
        }
    }
}

@Composable
private fun Toggle(label: String, on: Boolean, enabled: Boolean = true, change: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(label, Modifier.weight(1f))
        Switch(on, change, enabled = enabled)
    }
}
