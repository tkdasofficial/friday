package com.friday.platform

import android.content.Context
import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.preferencesDataStore
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map

private val Context.fridayPrefsDataStore by preferencesDataStore(name = "friday_shell_prefs")

data class PersistedShellState(
    val desiredEnabled: Boolean = false,
    val rebootRecoveryNote: String = "",
)

object FridayPreferences {
    private val KEY_DESIRED_ENABLED = booleanPreferencesKey("desired_enabled")
    private val KEY_REBOOT_NOTE = stringPreferencesKey("reboot_recovery_note")

    fun observe(context: Context): Flow<PersistedShellState> {
        return context.fridayPrefsDataStore.data.map { prefs ->
            PersistedShellState(
                desiredEnabled = prefs[KEY_DESIRED_ENABLED] ?: false,
                rebootRecoveryNote = prefs[KEY_REBOOT_NOTE] ?: "",
            )
        }
    }

    suspend fun read(context: Context): PersistedShellState = observe(context).first()

    suspend fun setDesiredEnabled(context: Context, enabled: Boolean) {
        context.fridayPrefsDataStore.edit { prefs ->
            prefs[KEY_DESIRED_ENABLED] = enabled
            if (!enabled) {
                prefs[KEY_REBOOT_NOTE] = ""
            }
        }
    }

    suspend fun setRebootRecoveryNote(context: Context, note: String) {
        context.fridayPrefsDataStore.edit { prefs ->
            prefs[KEY_REBOOT_NOTE] = note
        }
    }
}
