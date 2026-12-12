package com.friday.nativebridge

import android.content.Context
import android.content.res.AssetManager
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.File

data class RuntimeSnapshot(
    val state: String = "DISABLED",
    val voiceState: String = "IDLE",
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
    val framesProcessed: Long = 0L,
    val vadActive: Boolean = false,
    val ttsActive: Boolean = false,
    val nativeLoaded: Boolean = false,
    val configLoaded: Boolean = false,
    val configUsingDefaults: Boolean = true,
    val configVersion: String = "1.0.0",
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
                voiceState = "ERROR",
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
            syncConfigToAppStorage(context)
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

    fun pushAudioFrame(
        samples: ShortArray,
        length: Int,
        timestampNs: Long,
        seq: Int,
        sampleRate: Int,
    ): Int {
        if (!libraryLoaded || !initialized) return 6
        return nativePushAudioFrame(samples, length, timestampNs, seq, sampleRate)
    }

    fun pullTtsAudioChunk(outBuffer: ShortArray, maxSamples: Int = outBuffer.size): Int {
        if (!libraryLoaded || !initialized) return 0
        return nativePullTtsAudioChunk(outBuffer, maxSamples)
    }

    fun notifyAudioFocusChanged(focusChange: Int) {
        if (!libraryLoaded || !initialized) return
        nativeNotifyAudioFocusChanged(focusChange)
    }

    fun notifyAudioDeviceError(reason: String) {
        if (!libraryLoaded || !initialized) return
        nativeNotifyAudioDeviceError(reason)
        refreshSnapshot()
    }

    fun markAudioDeviceRecovered() {
        if (!libraryLoaded || !initialized) return
        nativeMarkAudioDeviceRecovered()
        refreshSnapshot()
    }

    fun cancelSpeech(): Int {
        if (!libraryLoaded || !initialized) return 6
        val code = nativeCancelSpeech()
        refreshSnapshot()
        return code
    }

    fun loadConfigHbin(configHbinPath: String): Int {
        if (!libraryLoaded || !initialized) return 6
        val code = nativeLoadConfigHbin(configHbinPath)
        refreshSnapshot()
        return code
    }

    fun updateConfigFromJsonl(jsonlPath: String, targetHbinPath: String): Int {
        if (!libraryLoaded || !initialized) return 6
        val code = nativeUpdateConfigFromJsonl(jsonlPath, targetHbinPath)
        refreshSnapshot()
        return code
    }

    suspend fun syncConfigToAppStorage(context: Context): File = withContext(Dispatchers.IO) {
        val configDir = File(context.filesDir, "config")
        if (!configDir.exists()) configDir.mkdirs()
        val targetConfig = File(configDir, "friday.hbin")
        if (hasValidHbinHeader(targetConfig)) {
            return@withContext targetConfig
        }
        val tempFile = File(configDir, "friday.hbin.tmp")
        runCatching {
            context.assets.open("config/friday.hbin").use { input ->
                tempFile.outputStream().use { output -> input.copyTo(output) }
            }
            if (hasValidHbinHeader(tempFile)) {
                if (targetConfig.exists()) {
                    targetConfig.delete()
                }
                tempFile.renameTo(targetConfig)
            } else {
                tempFile.delete()
            }
        }.onFailure {
            tempFile.delete()
        }
        targetConfig
    }

    private fun hasValidHbinHeader(file: File): Boolean {
        if (!file.exists() || !file.isFile || file.length() < 32L) return false
        return runCatching {
            val header = ByteArray(4)
            file.inputStream().use { input ->
                if (input.read(header) != 4) return false
            }
            header[0] == 'H'.code.toByte() &&
                header[1] == 'B'.code.toByte() &&
                header[2] == 'I'.code.toByte() &&
                header[3] == 'N'.code.toByte()
        }.getOrDefault(false)
    }

    fun refreshSnapshot() {
        if (!libraryLoaded) return
        val raw = nativeGetSnapshotJson()
        val obj = runCatching { JSONObject(raw) }.getOrNull() ?: return
        _snapshot.value = RuntimeSnapshot(
            state = obj.optString("state", "DISABLED"),
            voiceState = obj.optString("voiceState", "IDLE"),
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
            ttsActive = obj.optBoolean("ttsActive", false),
            nativeLoaded = true,
            configLoaded = obj.optBoolean("configLoaded", false),
            configUsingDefaults = obj.optBoolean("configUsingDefaults", true),
            configVersion = obj.optString("configVersion", "1.0.0"),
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
    private external fun nativePullTtsAudioChunk(outBuffer: ShortArray, maxSamples: Int): Int
    private external fun nativeNotifyAudioFocusChanged(focusChange: Int)
    private external fun nativeNotifyAudioDeviceError(reason: String)
    private external fun nativeMarkAudioDeviceRecovered()
    private external fun nativeCancelSpeech(): Int
    private external fun nativeLoadConfigHbin(configHbinPath: String): Int
    private external fun nativeUpdateConfigFromJsonl(jsonlPath: String, targetHbinPath: String): Int
    private external fun nativeGetSnapshotJson(): String
    private external fun nativeDestroy()
}
