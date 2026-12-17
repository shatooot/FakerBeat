package com.mastering.app

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val brain = GenreBrain(applicationContext)
        setContent {
            MaterialTheme(colorScheme = darkColorScheme(
                primary = Color(0xFF7CDBB0),
                secondary = Color(0xFFB7A7FF),
                background = Color(0xFF10131A),
                surface = Color(0xFF191E28)
            )) {
                MasteringScreen(brain)
            }
        }
    }
}

@androidx.compose.runtime.Composable
private fun MasteringScreen(brain: GenreBrain) {
    var running by remember { mutableStateOf(false) }
    var selectedGenre by remember { mutableStateOf("Melodic Techno") }
    var menuExpanded by remember { mutableStateOf(false) }
    var trunkCount by remember { mutableStateOf(0) }
    var telemetry by remember { mutableStateOf(FloatArray(8) { 0f }) }
    val genres = listOf("Melodic Techno", "Hip-Hop", "Ambient")
    val controls = listOf(
        Triple("Sub", NativeEngine.ParamId.EQ_SUB_DB, -6f..6f),
        Triple("Low-Mid", NativeEngine.ParamId.EQ_LOW_MID_DB, -6f..6f),
        Triple("High-Mid", NativeEngine.ParamId.EQ_HIGH_MID_DB, -6f..6f),
        Triple("Air", NativeEngine.ParamId.EQ_AIR_DB, -6f..6f),
        Triple("Drive", NativeEngine.ParamId.DRIVE, 1f..8f),
        Triple("Ceiling", NativeEngine.ParamId.CEILING_DB, -12f..0f)
    )

    LaunchedEffect(Unit) {
        NativeEngine.prepare(48_000.0)
        trunkCount = brain.load(selectedGenre).trackCount
        while (true) {
            NativeEngine.popTelemetry()?.let { telemetry = it }
            delay(100)
        }
    }

    Surface(modifier = Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        Column(
            modifier = Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            Text("MASTERING ENGINE", style = MaterialTheme.typography.labelLarge, color = MaterialTheme.colorScheme.primary)
            Text("MasteringApp", style = MaterialTheme.typography.headlineLarge)
            Card {
                Column(Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Text("Audio Engine", style = MaterialTheme.typography.titleMedium)
                    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        Button(onClick = {
                            if (running) {
                                NativeEngine.stopAudio()
                                running = false
                            } else {
                                running = NativeEngine.startAudio()
                            }
                        }) { Text(if (running) "Stop" else "Start") }
                        Button(onClick = { NativeEngine.pushParameter(NativeEngine.ParamId.RESET_METERS, 1.0) }) {
                            Text("Reset Meters")
                        }
                    }
                    Text(if (running) "Output active · 220 Hz test tone" else "Engine stopped")
                }
            }
            Card {
                Column(Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text("Genre Brain", style = MaterialTheme.typography.titleMedium)
                    Button(onClick = { menuExpanded = true }) {
                        Text(selectedGenre)
                    }
                    DropdownMenu(expanded = menuExpanded, onDismissRequest = { menuExpanded = false }) {
                        genres.forEach { genre ->
                            DropdownMenuItem(text = { Text(genre) }, onClick = {
                                selectedGenre = genre
                                trunkCount = brain.load(genre).trackCount
                                menuExpanded = false
                            })
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        Button(onClick = {
                            val frame = NativeEngine.popTelemetry() ?: telemetry
                            runCatching { brain.refine(selectedGenre, frame) }
                                .onSuccess { trunkCount = it.trackCount }
                        }) { Text("Refine Trunk") }
                        Text("$trunkCount tracks learned", modifier = Modifier.padding(top = 12.dp))
                    }
                }
            }
            Card {
                Column(Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    Text("Tone & Dynamics", style = MaterialTheme.typography.titleMedium)
                    controls.forEach { (label, paramId, range) ->
                        var value by remember(paramId) { mutableFloatStateOf(if (label == "Drive") 1f else 0f) }
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                            Text(label)
                            Text(if (label == "Drive") "%.2fx".format(value) else "%.1f dB".format(value))
                        }
                        Slider(
                            value = value,
                            onValueChange = {
                                value = it
                                NativeEngine.pushParameter(paramId, it.toDouble())
                            },
                            valueRange = range
                        )
                    }
                }
            }
            Card {
                Column(Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text("Live Telemetry", style = MaterialTheme.typography.titleMedium)
                    Text("Peak L  ${"%.3f".format(telemetry[0])}     Peak R  ${"%.3f".format(telemetry[1])}")
                    Text("Phase correlation  ${"%.2f".format(telemetry[2])}")
                    Text("Integrated loudness  ${"%.1f".format(telemetry[7])} LUFS")
                    Spacer(Modifier.height(2.dp))
                    listOf("Sub", "Low-Mid", "High-Mid", "Air").forEachIndexed { index, band ->
                        Text("$band  ${"%.1f".format(telemetry[index + 3])} dB")
                    }
                }
            }
        }
    }
}
