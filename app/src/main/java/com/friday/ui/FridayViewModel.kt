package com.friday.ui

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.friday.nativebridge.FridayNativeBridge
import com.friday.nativebridge.RuntimeSnapshot
import com.friday.platform.FridayPreferences
import com.friday.platform.PermissionCoordinator
import com.friday.platform.PermissionState
import com.friday.service.FridayForegroundService
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

data class FridayUiState(
    val snapshot: RuntimeSnapshot = RuntimeSnapshot(),
    val serviceActive: Boolean = false,
    val permissions: PermissionState = PermissionState(),
    val desiredEnabled: Boolean = false,
    val rebootRecoveryNote: String = "",
)

class FridayViewModel(application: Application) : AndroidViewModel(application) {

    private val _uiState = MutableStateFlow(FridayUiState())
    val uiState: StateFlow<FridayUiState> = _uiState.asStateFlow()

    init {
        refreshPermissions()
        viewModelScope.launch {
            FridayNativeBridge.ensureInitialized(getApplication())
        }
        viewModelScope.launch {
            FridayNativeBridge.snapshot.collect { snap ->
                _uiState.update { it.copy(snapshot = snap) }
            }
        }
        viewModelScope.launch {
            FridayForegroundService.serviceActive.collect { active ->
                _uiState.update { it.copy(serviceActive = active) }
            }
        }
        viewModelScope.launch {
            FridayPreferences.observe(getApplication()).collect { prefs ->
                _uiState.update {
                    it.copy(
                        desiredEnabled = prefs.desiredEnabled,
                        rebootRecoveryNote = prefs.rebootRecoveryNote,
                    )
                }
            }
        }
    }

    fun refreshPermissions() {
        val perms = PermissionCoordinator.currentState(getApplication())
        _uiState.update { it.copy(permissions = perms) }
    }

    fun toggleAssistant(onRequestPermissions: () -> Unit) {
        val ctx = getApplication<Application>()
        refreshPermissions()
        val current = _uiState.value
        if (current.serviceActive) {
            FridayForegroundService.stopService(ctx)
            return
        }
        if (!current.permissions.allRequiredGranted) {
            onRequestPermissions()
            return
        }
        val started = FridayForegroundService.startService(ctx)
        if (!started) {
            viewModelScope.launch {
                FridayPreferences.setRebootRecoveryNote(
                    ctx,
                    "Android prevented foreground service startup. Please try enabling again.",
                )
            }
        } else {
            viewModelScope.launch {
                FridayPreferences.setRebootRecoveryNote(ctx, "")
            }
        }
    }
}
