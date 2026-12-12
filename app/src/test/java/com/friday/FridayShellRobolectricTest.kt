package com.friday

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import androidx.test.core.app.ApplicationProvider
import com.friday.nativebridge.FridayNativeBridge
import com.friday.platform.PermissionCoordinator
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [36])
class FridayShellRobolectricTest {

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
    }

    @Test
    fun `native bridge snapshot defaults remain offline and privacy-safe`() {
        val snap = FridayNativeBridge.snapshot.value
        assertFalse(snap.rulesReady)
        assertFalse(snap.dbReady)
        assertEquals("DISABLED", snap.state)
    }
}
