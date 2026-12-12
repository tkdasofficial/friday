package com.friday

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.test.core.app.ApplicationProvider
import com.example.ui.theme.FridayTheme
import com.friday.nativebridge.FridayNativeBridge
import com.friday.nativebridge.RuntimeSnapshot
import com.friday.platform.PermissionCoordinator
import com.friday.platform.PermissionState
import com.friday.ui.FridayScreen
import com.friday.ui.FridayUiState
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [36])
class FridayShellRobolectricTest {

    @get:Rule
    val composeRule = createComposeRule()

    @Test
    fun `package name and version match specification`() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        assertEquals("com.friday", context.packageName)
        val pkgInfo = context.packageManager.getPackageInfo(context.packageName, 0)
        assertEquals("1.0.0-FRIDAY", pkgInfo.versionName)
        assertEquals(100L, pkgInfo.longVersionCode)
    }

    @Test
    fun `manifest omits camera and internet permissions`() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val pkgInfo = context.packageManager.getPackageInfo(
            context.packageName,
            PackageManager.GET_PERMISSIONS,
        )
        val requested = pkgInfo.requestedPermissions?.toSet() ?: emptySet()
        assertTrue(requested.contains(Manifest.permission.RECORD_AUDIO))
        assertTrue(requested.contains(Manifest.permission.FOREGROUND_SERVICE_MICROPHONE))
        assertFalse(requested.contains(Manifest.permission.CAMERA))
        assertFalse(requested.contains(Manifest.permission.INTERNET))
    }

    @Test
    fun `runtime permissions list excludes camera and internet`() {
        val required = PermissionCoordinator.requiredRuntimePermissions().toSet()
        assertTrue(required.contains(Manifest.permission.RECORD_AUDIO))
        assertFalse(required.contains(Manifest.permission.CAMERA))
        assertFalse(required.contains(Manifest.permission.INTERNET))
    }

    @Test
    fun `synced conversational database and rules assets are packaged`() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val requiredAssets = listOf(
            "RULES/REGISTRY/rules_manifest.hbin",
            "RULES/REGISTRY/rules_index.hbin",
            "RULES/CORE/core_behavior.hbin",
            "DATABASE/CONVERSATIONAL/CORE/database_manifest.hbin",
            "DATABASE/CONVERSATIONAL/CORE/database_integrity.hbin",
            "DATABASE/CONVERSATIONAL/VOCABULARY/english_words.hbin",
            "DATABASE/CONVERSATIONAL/VOCABULARY/hindi_words.hbin",
            "DATABASE/CONVERSATIONAL/VOCABULARY/hinglish_words.hbin",
            "DATABASE/CONVERSATIONAL/GRAMMAR/sentence_structure.hbin",
            "DATABASE/CONVERSATIONAL/INDEX/global_word_index.hbin",
            "DATABASE/CONVERSATIONAL/SYSTEM/integrity_registry.hbin",
            "DATABASE/CONVERSATIONAL/SYSTEM/schema_version.hbin",
        )
        for (assetPath in requiredAssets) {
            val header = ByteArray(4)
            val bytesRead = context.assets.open(assetPath).use { it.read(header) }
            assertEquals("Failed to read header for $assetPath", 4, bytesRead)
            assertEquals("Invalid HBIN magic in $assetPath", "HBIN", String(header, Charsets.US_ASCII))
        }
        val dbVocab = context.assets.list("DATABASE/CONVERSATIONAL/VOCABULARY")?.toSet() ?: emptySet()
        assertTrue("Expected VOCABULARY assets in list, got: $dbVocab", dbVocab.contains("english_words.hbin"))
        val rulesReg = context.assets.list("RULES/REGISTRY")?.toSet() ?: emptySet()
        assertTrue("Expected RULES/REGISTRY assets in list, got: $rulesReg", rulesReg.contains("rules_manifest.hbin"))

        val configHeader = ByteArray(4)
        val configRead = context.assets.open("config/friday.hbin").use { it.read(configHeader) }
        assertEquals("Failed to read config/friday.hbin header", 4, configRead)
        assertEquals("Invalid HBIN magic in config/friday.hbin", "HBIN", String(configHeader, Charsets.US_ASCII))
    }

    @Test
    fun `config hbin installs to app storage and recovers when missing or corrupted`() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val targetConfig = java.io.File(context.filesDir, "config/friday.hbin")
        if (targetConfig.exists()) targetConfig.delete()

        val installed = kotlinx.coroutines.runBlocking {
            FridayNativeBridge.syncConfigToAppStorage(context)
        }
        assertTrue("Installed config file must exist", installed.exists())
        assertTrue("Installed config file must be >= 32 bytes", installed.length() >= 32L)
        val installedBytes = installed.readBytes()
        assertEquals("HBIN", String(installedBytes, 0, 4, Charsets.US_ASCII))

        // Corrupt header on disk and confirm sync repairs it from bundled asset
        installed.writeBytes(byteArrayOf('B'.code.toByte(), 'A'.code.toByte(), 'D'.code.toByte(), 0))
        val repaired = kotlinx.coroutines.runBlocking {
            FridayNativeBridge.syncConfigToAppStorage(context)
        }
        val repairedBytes = repaired.readBytes()
        assertEquals("HBIN", String(repairedBytes, 0, 4, Charsets.US_ASCII))
        assertTrue("Repaired config must restore full HBIN length", repairedBytes.size >= 32)
    }

    @Test
    fun `native bridge snapshot defaults remain offline and privacy-safe`() {
        val snap = FridayNativeBridge.snapshot.value
        assertFalse(snap.rulesReady)
        assertFalse(snap.dbReady)
        assertFalse(snap.ttsActive)
        assertEquals("DISABLED", snap.state)
        assertEquals("IDLE", snap.voiceState)
    }

    @Test
    fun `ui renders voice-only controls without transcripts or chat affordances`() {
        composeRule.setContent {
            FridayTheme {
                FridayScreen(
                    uiState = FridayUiState(
                        snapshot = RuntimeSnapshot(
                            state = "LISTENING",
                            voiceState = "LISTENING",
                            rulesReady = true,
                            dbReady = true,
                        ),
                        serviceActive = true,
                        permissions = PermissionState(
                            recordAudioGranted = true,
                            postNotificationsGranted = true,
                        ),
                    ),
                    onToggleAssistant = {},
                    onRequestPermissions = {},
                )
            }
        }

        composeRule.onNodeWithTag("friday_toggle_button").assertIsDisplayed()
        composeRule.onNodeWithTag("voice_orb_button").assertIsDisplayed()
        composeRule.onNodeWithTag("voice_status_label").assertIsDisplayed()
        composeRule.onNodeWithText("Disable FRIDAY").assertIsDisplayed()

        // Ensure zero diagnostic/chat/transcript tabs exist in the voice-only UI
        composeRule.onNodeWithTag("nav_knowledge_db").assertDoesNotExist()
        composeRule.onNodeWithTag("nav_rules_registry").assertDoesNotExist()
        composeRule.onNodeWithTag("probe_greeting").assertDoesNotExist()
    }
}
