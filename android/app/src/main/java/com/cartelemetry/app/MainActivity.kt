package com.cartelemetry.app

import android.Manifest
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Notifications
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch

class MainActivity : ComponentActivity() {
    private val askNotifications = registerForActivityResult(ActivityResultContracts.RequestPermission()) {}

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        Repo.init(this)
        Account.init(this)
        if (savedInstanceState == null && Build.VERSION.SDK_INT >= 33) askNotifications.launch(Manifest.permission.POST_NOTIFICATIONS)
        setContent {
            MaterialTheme(colorScheme = if (isSystemInDarkTheme()) Dark else Light) {
                Surface(Modifier.fillMaxSize()) { App(this) }
            }
        }
    }

    override fun onStart() {
        super.onStart()
        CarService.start(this) // also restarts it after "Stop" in the notification
    }
}

private val Dark = darkColorScheme(
    primary = Color(0xFF5D95F2), onPrimary = Color(0xFF0B1B36), background = Color(0xFF0E1115), surface = Color(0xFF0E1115),
    surfaceContainer = Color(0xFF171B21), surfaceVariant = Color(0xFF171B21), onSurface = Color(0xFFE7EAEE),
    onBackground = Color(0xFFE7EAEE), onSurfaceVariant = Color(0xFF9AA3B0), outlineVariant = Color(0xFF272D36),
    secondaryContainer = Color(0xFF24344F), onSecondaryContainer = Color(0xFFD5E3FF), error = Color(0xFFF06060),
)
private val Light = lightColorScheme(
    primary = Color(0xFF2F6FD6), background = Color(0xFFF4F5F7), surface = Color(0xFFF4F5F7), surfaceContainer = Color.White,
    surfaceVariant = Color.White, onSurface = Color(0xFF14171C), onBackground = Color(0xFF14171C),
    onSurfaceVariant = Color(0xFF5D6673), outlineVariant = Color(0xFFE1E4E9), secondaryContainer = Color(0xFFDCE7FB),
    onSecondaryContainer = Color(0xFF14305F), error = Color(0xFFC02B2B),
)

@Composable
private fun App(activity: MainActivity) {
    val user by Account.user.collectAsState()
    var skipped by remember { mutableStateOf(Repo.skippedLogin) }
    if (user == null && !skipped) {
        Login(activity) { Repo.skippedLogin = true; skipped = true }
        return
    }
    val tabs = listOf("Home" to Icons.Filled.Home, "Health" to Icons.Filled.Favorite,
        "Alarms" to Icons.Filled.Notifications, "Settings" to Icons.Filled.Settings)
    var tab by rememberSaveable { mutableIntStateOf(0) }
    BackHandler(enabled = tab != 0) { tab = 0 }
    val state by Repo.state.collectAsState()
    Scaffold(
        bottomBar = {
            NavigationBar {
                tabs.forEachIndexed { i, (name, icon) ->
                    NavigationBarItem(selected = tab == i, onClick = { tab = i }, icon = { Icon(icon, null) }, label = { Text(name) })
                }
            }
        },
    ) { inner ->
        Column(Modifier.padding(inner).fillMaxSize()) {
            StatusBar(state)
            when (tab) {
                0 -> HomeScreen(state)
                1 -> HealthScreen(state)
                2 -> AlarmsScreen()
                else -> SettingsScreen(state, user) { Account.signOut(); Repo.skippedLogin = false; skipped = false }
            }
        }
    }
}

@Composable
private fun Login(activity: MainActivity, onSkip: () -> Unit) {
    val scope = rememberCoroutineScope()
    var error by remember { mutableStateOf<String?>(null) }
    Column(
        Modifier.fillMaxSize().safeDrawingPadding().padding(32.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp, Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Icon(painterResource(R.drawable.ic_car), null, Modifier.size(88.dp), tint = MaterialTheme.colorScheme.primary)
        Text("WrenchWise", style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
        Text("Live speed, location, alarms and vehicle health.", textAlign = TextAlign.Center, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Button(
            onClick = { error = null; scope.launch { Account.signIn(activity) { error = it } } },
            enabled = Account.available, modifier = Modifier.fillMaxWidth().padding(top = 24.dp),
        ) { Text("Sign in with Google") }
        if (!Account.available) {
            Text("Google sign-in isn't set up yet. It needs your Firebase project.", textAlign = TextAlign.Center,
                style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        error?.let { Text(it, color = MaterialTheme.colorScheme.error, textAlign = TextAlign.Center) }
        TextButton(onClick = onSkip) { Text("Continue without an account") }
    }
}
