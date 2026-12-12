package com.friday.nativebridge

import android.content.Context
import android.content.res.AssetManager
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

data class RuntimeSnapshot(
    val state: String = "DISABLED",
    val rulesReady: Boolean = false,
    val integrityVerified: Boolean = false,
    val totalRules: Int = 0,
    val cachedRules: Int = 0,
    val rulesetVersion: String = "0.0.0",
    val dbReady: Boolean = false,
    val dbIntegrityVerified: Boolean = false,
    val dbIndexedRecords: Int = 0,
    val dbCacheEntries: Int = 0,
    val dbCacheCapacity: Int = 0,
    val dbRamBytes: Long = 0L,
    val dbVersion: String = "0.0.0",
    val lastErrorCode: String = "OK",
    val framesProcessed: Long = 0,
    val vadActive: Boolean = false,
    val nativeLoaded: Boolean = false,
)

data class RuleSummaryItem(
    val id: String,
    val category: String,
    val name: String,
    val priority: Int,
    val enabled: Boolean,
)

data class ModuleSummaryItem(
    val path: String,
    val category: String,
    val ruleCount: Int,
    val maxPriority: Int,
)

data class VoiceTurnResult(
    val response: String,
    val language: String,
    val refused: Boolean,
    val ruleId: String,
    val error: String? = null,
)

data class KnowledgeItem(
    val id: String,
    val title: String,
    val subtitle: String,
    val detail: String,
    val badge: String,
)

data class KnowledgeInspectionResult(
    val mode: String = "PIPELINE",
    val items: List<KnowledgeItem> = emptyList(),
    val pipelineLanguage: String = "",
    val pipelineScript: String = "",
    val pipelineIntent: String = "",
    val pipelineGraphemeCount: Int = 0,
    val pipelineTokenCount: Int = 0,
    val pipelineLexMatches: Int = 0,
    val pipelineMorphMatches: Int = 0,
    val pipelineSemanticMatches: Int = 0,
    val pipelineAmbiguous: Boolean = false,
    val pipelineClarification: String = "",
    val error: String? = null,
)

object FridayNativeBridge {
    private val _snapshot = MutableStateFlow(RuntimeSnapshot())
    val snapshot: StateFlow<RuntimeSnapshot> = _snapshot.asStateFlow()

    @Volatile
    private var libraryLoaded = false

    @Volatile
    private var initialized = false

    init {
        try {
            System.loadLibrary("friday_core")
            libraryLoaded = true
        } catch (_: UnsatisfiedLinkError) {
            libraryLoaded = false
        }
    }

    suspend fun ensureInitialized(context: Context): Int = withContext(Dispatchers.IO) {
        if (!libraryLoaded) {
            _snapshot.value = RuntimeSnapshot(
                state = "ERROR",
                lastErrorCode = "NATIVE_LIB_MISSING",
                nativeLoaded = false,
            )
            return@withContext -1
        }
        if (!initialized) {
            val targetRulesDir = File(context.filesDir, "RULES")
            val targetDbDir = File(context.filesDir, "DATABASE/CONVERSATIONAL")
            extractAssetsDir(context.assets, "RULES", targetRulesDir)
            extractAssetsDir(context.assets, "DATABASE/CONVERSATIONAL", targetDbDir)
            listOf(
                "CACHE/vocabulary_cache",
                "CACHE/grammar_cache",
                "CACHE/semantic_cache",
                "CACHE/active_context_cache",
                "BACKUP",
                "TRAINING_DATA/RAW",
                "TRAINING_DATA/CLEANED",
                "TRAINING_DATA/NORMALIZED",
                "TRAINING_DATA/ANNOTATED",
                "TRAINING_DATA/TRAIN",
                "TRAINING_DATA/VALIDATION",
                "TRAINING_DATA/TEST",
            ).forEach { File(targetDbDir, it).mkdirs() }
            val status = nativeCreate(targetRulesDir.absolutePath, targetDbDir.absolutePath)
            initialized = (status == 0)
            refreshSnapshot()
            return@withContext status
        }
        refreshSnapshot()
        0
    }

    fun startNative(micGranted: Boolean, fgsEligible: Boolean): Int {
        if (!libraryLoaded || !initialized) return 6
        val code = nativeStart(micGranted, fgsEligible)
        refreshSnapshot()
        return code
    }

    fun stopNative(): Int {
        if (!libraryLoaded || !initialized) return 0
        val code = nativeStop()
        refreshSnapshot()
        return code
    }

    fun pushAudioFrame(samples: ShortArray, length: Int, timestampNs: Long, seq: Int, sampleRate: Int): Int {
        if (!libraryLoaded || !initialized) return 6
        return nativePushAudioFrame(samples, length, timestampNs, seq, sampleRate)
    }

    fun cancelSpeech(): Int {
        if (!libraryLoaded || !initialized) return 6
        val code = nativeCancelSpeech()
        refreshSnapshot()
        return code
    }

    fun refreshSnapshot() {
        if (!libraryLoaded) return
        val raw = nativeGetSnapshotJson()
        val obj = runCatching { JSONObject(raw) }.getOrNull() ?: return
        _snapshot.value = RuntimeSnapshot(
            state = obj.optString("state", "DISABLED"),
            rulesReady = obj.optBoolean("rulesReady", false),
            integrityVerified = obj.optBoolean("integrityVerified", false),
            totalRules = obj.optInt("totalRules", 0),
            cachedRules = obj.optInt("cachedRules", 0),
            rulesetVersion = obj.optString("rulesetVersion", "0.0.0"),
            dbReady = obj.optBoolean("dbReady", false),
            dbIntegrityVerified = obj.optBoolean("dbIntegrityVerified", false),
            dbIndexedRecords = obj.optInt("dbIndexedRecords", 0),
            dbCacheEntries = obj.optInt("dbCacheEntries", 0),
            dbCacheCapacity = obj.optInt("dbCacheCapacity", 0),
            dbRamBytes = obj.optLong("dbRamBytes", 0L),
            dbVersion = obj.optString("dbVersion", "0.0.0"),
            lastErrorCode = obj.optString("lastErrorCode", "OK"),
            framesProcessed = obj.optLong("framesProcessed", 0L),
            vadActive = obj.optBoolean("vadActive", false),
            nativeLoaded = true,
        )
    }

    suspend fun loadRulesByCategory(category: String): List<RuleSummaryItem> = withContext(Dispatchers.IO) {
        if (!libraryLoaded || !initialized) return@withContext emptyList()
        val raw = nativeGetRulesSummaryJson(category)
        refreshSnapshot()
        val arr = runCatching { JSONArray(raw) }.getOrNull() ?: return@withContext emptyList()
        buildList {
            for (i in 0 until arr.length()) {
                val o = arr.getJSONObject(i)
                add(
                    RuleSummaryItem(
                        id = o.optString("id"),
                        category = o.optString("category"),
                        name = o.optString("name"),
                        priority = o.optInt("priority"),
                        enabled = o.optBoolean("enabled", true),
                    )
                )
            }
        }
    }

    suspend fun loadManifestModules(): List<ModuleSummaryItem> = withContext(Dispatchers.IO) {
        if (!libraryLoaded || !initialized) return@withContext emptyList()
        val raw = nativeGetRulesSummaryJson("")
        val arr = runCatching { JSONArray(raw) }.getOrNull() ?: return@withContext emptyList()
        buildList {
            for (i in 0 until arr.length()) {
                val o = arr.getJSONObject(i)
                add(
                    ModuleSummaryItem(
                        path = o.optString("path"),
                        category = o.optString("category"),
                        ruleCount = o.optInt("ruleCount"),
                        maxPriority = o.optInt("maxPriority"),
                    )
                )
            }
        }
    }

    suspend fun inspectKnowledge(mode: String, query: String): KnowledgeInspectionResult =
        withContext(Dispatchers.IO) {
            if (!libraryLoaded || !initialized) {
                return@withContext KnowledgeInspectionResult(mode = mode, error = "Native core not ready")
            }
            val raw = nativeInspectKnowledgeJson(mode, query)
            refreshSnapshot()
            val obj = runCatching { JSONObject(raw) }.getOrNull()
                ?: return@withContext KnowledgeInspectionResult(mode = mode, error = "Malformed response")
            if (obj.has("error")) {
                return@withContext KnowledgeInspectionResult(mode = mode, error = obj.optString("error"))
            }
            if (mode == "PIPELINE") {
                return@withContext KnowledgeInspectionResult(
                    mode = "PIPELINE",
                    pipelineLanguage = obj.optString("language"),
                    pipelineScript = obj.optString("script"),
                    pipelineIntent = obj.optString("intent"),
                    pipelineGraphemeCount = obj.optInt("graphemeCount"),
                    pipelineTokenCount = obj.optInt("tokenCount"),
                    pipelineLexMatches = obj.optInt("lexMatches"),
                    pipelineMorphMatches = obj.optInt("morphMatches"),
                    pipelineSemanticMatches = obj.optInt("semanticMatches"),
                    pipelineAmbiguous = obj.optBoolean("ambiguous", false),
                    pipelineClarification = obj.optString("clarification"),
                )
            }
            val arr = obj.optJSONArray("items") ?: JSONArray()
            val list = buildList {
                for (i in 0 until arr.length()) {
                    val o = arr.getJSONObject(i)
                    val item = when (mode) {
                        "VOCABULARY" -> KnowledgeItem(
                            id = o.optString("id"),
                            title = "${o.optString("canonical")} (${o.optString("language")})",
                            subtitle = "${o.optString("script")} • ${o.optString("pos")} • ${o.optInt("senseCount")} sense(s)",
                            detail = o.optString("primaryMeaning"),
                            badge = if (o.optBoolean("verified")) "VERIFIED" else "SYNTHETIC",
                        )
                        "GRAMMAR" -> KnowledgeItem(
                            id = o.optString("id"),
                            title = o.optString("title"),
                            subtitle = "${obj.optString("language").uppercase()} • ${o.optString("category")}",
                            detail = "OK: ${o.optString("positive")}\nErr: ${o.optString("negative")}",
                            badge = "GRAMMAR",
                        )
                        "SEMANTICS" -> KnowledgeItem(
                            id = o.optString("id"),
                            title = "${o.optString("source")} <-> ${o.optString("target")}",
                            subtitle = "${o.optString("relation")} • interchangeable=${o.optBoolean("interchangeable")}",
                            detail = o.optString("explanation"),
                            badge = "SEMANTICS",
                        )
                        "DIALOGUE" -> KnowledgeItem(
                            id = "${obj.optString("conversationId")}-T${o.optInt("turn")}",
                            title = "${o.optString("role").uppercase()}: ${o.optString("text")}",
                            subtitle = "Intent: ${o.optString("intent")}",
                            detail = "",
                            badge = if (o.optBoolean("synthetic")) "SYNTHETIC" else "VERIFIED",
                        )
                        else -> KnowledgeItem(
                            id = o.optString("id"),
                            title = o.optString("concept"),
                            subtitle = "${o.optString("kind")} • ${o.optString("en")}",
                            detail = "HI: ${o.optString("hi")}\nHG: ${o.optString("hinglish")}",
                            badge = "MULTILINGUAL",
                        )
                    }
                    add(item)
                }
            }
            KnowledgeInspectionResult(mode = mode, items = list)
        }

    suspend fun evaluateDiagnosticUtterance(utterance: String, confidence: Float = 1.0f): VoiceTurnResult =
        withContext(Dispatchers.IO) {
            if (!libraryLoaded || !initialized) {
                return@withContext VoiceTurnResult(
                    response = "",
                    language = "en",
                    refused = true,
                    ruleId = "FRD-CORE-011",
                    error = "Native core not initialized",
                )
            }
            val raw = nativeEvaluateVoiceTurn(utterance, confidence)
            refreshSnapshot()
            val obj = runCatching { JSONObject(raw) }.getOrNull()
                ?: return@withContext VoiceTurnResult("", "en", true, "", "Malformed response")
            if (obj.has("error")) {
                return@withContext VoiceTurnResult("", "en", true, "", obj.optString("error"))
            }
            VoiceTurnResult(
                response = obj.optString("response"),
                language = obj.optString("language", "en"),
                refused = obj.optBoolean("refused", false),
                ruleId = obj.optString("ruleId", ""),
            )
        }

    private fun extractAssetsDir(assets: AssetManager, assetPath: String, destDir: File) {
        val entries = assets.list(assetPath) ?: return
        if (entries.isEmpty()) {
            runCatching {
                assets.open(assetPath).use { input ->
                    destDir.parentFile?.mkdirs()
                    destDir.outputStream().use { output -> input.copyTo(output) }
                }
            }.onFailure {
                destDir.mkdirs()
            }
        } else {
            if (!destDir.exists()) destDir.mkdirs()
            for (entry in entries) {
                extractAssetsDir(assets, "$assetPath/$entry", File(destDir, entry))
            }
        }
    }

    private external fun nativeCreate(rulesRootPath: String, dbRootPath: String): Int
    private external fun nativeStart(micPermissionGranted: Boolean, fgsEligible: Boolean): Int
    private external fun nativeStop(): Int
    private external fun nativePushAudioFrame(
        pcmSamples: ShortArray,
        length: Int,
        timestampNs: Long,
        sequenceNumber: Int,
        sampleRateHz: Int,
    ): Int
    private external fun nativeCancelSpeech(): Int
    private external fun nativeGetSnapshotJson(): String
    private external fun nativeGetRulesSummaryJson(categoryFilter: String): String
    private external fun nativeInspectKnowledgeJson(mode: String, query: String): String
    private external fun nativeEvaluateVoiceTurn(utterance: String, confidence: Float): String
    private external fun nativeDestroy()
}
