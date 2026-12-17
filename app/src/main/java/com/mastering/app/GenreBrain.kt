package com.mastering.app

import android.content.Context
import java.io.File
import java.util.Locale
import kotlinx.serialization.Serializable
import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.Json

@Serializable
data class StandardArchitecture(
    val targetLufs: Double,
    val truePeakDb: Double,
    val crestFactorDb: Double,
    val spectralTiltDb: Double
)

@Serializable
data class GenreTrunk(
    val genre: String,
    val trackCount: Int,
    val standardArchitecture: StandardArchitecture,
    val learnedParams: Map<String, Double>,
    val history: List<String> = emptyList()
)

class GenreBrain(context: Context) {
    private val directory = File(context.filesDir, "trunks").apply { mkdirs() }
    private val json = Json { prettyPrint = true; ignoreUnknownKeys = true }

    fun load(genre: String): GenreTrunk {
        val file = trunkFile(genre)
        if (file.exists()) return json.decodeFromString<GenreTrunk>(file.readText())
        val trunk = GenreTrunk(
            genre = genre,
            trackCount = 0,
            standardArchitecture = architectureFor(genre),
            learnedParams = mapOf("sub" to 0.0, "lowMid" to 0.0, "highMid" to 0.0, "air" to 0.0)
        )
        save(trunk)
        return trunk
    }

    fun refine(genre: String, telemetry: FloatArray): GenreTrunk {
        require(telemetry.size >= 8) { "Expected a complete telemetry frame" }
        val trunk = load(genre)
        val names = listOf("sub", "lowMid", "highMid", "air")
        val measured = telemetry.sliceArray(3..6)
        val old = trunk.learnedParams
        val updated = names.mapIndexed { index, name ->
            val learnedDb = old[name] ?: 0.0
            val telemetryDb = measured[index].toDouble().coerceIn(-48.0, 0.0)
            val target = -18.0
            val observation = (target - telemetryDb) * 0.08
            val ema = 0.15 * observation + 0.85 * learnedDb
            name to (0.75 * ema + 0.25 * 0.0).coerceIn(-4.0, 4.0)
        }.toMap()
        val next = trunk.copy(
            trackCount = trunk.trackCount + 1,
            learnedParams = updated,
            history = (trunk.history + "Refined from telemetry (LUFS ${"%.1f".format(Locale.US, telemetry[7])})").takeLast(50)
        )
        save(next)
        val ids = listOf(
            NativeEngine.ParamId.EQ_SUB_DB,
            NativeEngine.ParamId.EQ_LOW_MID_DB,
            NativeEngine.ParamId.EQ_HIGH_MID_DB,
            NativeEngine.ParamId.EQ_AIR_DB
        )
        names.forEachIndexed { index, name -> NativeEngine.pushParameter(ids[index], updated.getValue(name)) }
        return next
    }

    private fun save(trunk: GenreTrunk) {
        val file = trunkFile(trunk.genre)
        val temporary = File(directory, "${file.name}.tmp")
        temporary.writeText(json.encodeToString(trunk))
        if (!temporary.renameTo(file)) {
            temporary.copyTo(file, overwrite = true)
            temporary.delete()
        }
    }

    private fun trunkFile(genre: String): File {
        val slug = genre.lowercase(Locale.ROOT).replace(Regex("[^a-z0-9]+"), "-").trim('-')
        require(slug.isNotEmpty()) { "Genre must contain letters or digits" }
        return File(directory, "$slug.json")
    }

    private fun architectureFor(genre: String) = when (genre) {
        "Hip-Hop" -> StandardArchitecture(-9.0, -1.0, 8.0, -1.0)
        "Ambient" -> StandardArchitecture(-16.0, -1.0, 12.0, 0.0)
        else -> StandardArchitecture(-10.0, -1.0, 8.0, 0.5)
    }
}
