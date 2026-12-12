package com.friday.ui

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.friday.nativebridge.FridayNativeBridge
import com.friday.nativebridge.KnowledgeInspectionResult
import com.friday.nativebridge.ModuleSummaryItem
import com.friday.nativebridge.RuleSummaryItem
import com.friday.nativebridge.RuntimeSnapshot
import com.friday.nativebridge.VoiceTurnResult
import com.friday.platform.FridayPreferences
import com.friday.platform.PermissionCoordinator
import com.friday.platform.PermissionState
import com.friday.service.FridayForegroundService
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

enum class FridayTab {
    VOICE_CORE,
    KNOWLEDGE_DB,
    RULES_REGISTRY,
}

data class FridayUiState(
    val snapshot: RuntimeSnapshot = RuntimeSnapshot(),
    val serviceActive: Boolean = false,
    val permissions: PermissionState = PermissionState(),
    val desiredEnabled: Boolean = false,
    val rebootRecoveryNote: String = "",
    val selectedCategory: String = "CORE",
    val categoryRules: List<RuleSummaryItem> = emptyList(),
    val modules: List<ModuleSummaryItem> = emptyList(),
    val diagnosticResult: VoiceTurnResult? = null,
    val activeTab: FridayTab = FridayTab.VOICE_CORE,
    val knowledgeMode: String = "PIPELINE",
    val knowledgeQuery: String = "Give me something light.",
    val knowledgeResult: KnowledgeInspectionResult? = null,
)

class FridayViewModel(application: Application) : AndroidViewModel(application) {

    private val _uiState = MutableStateFlow(FridayUiState())
    val uiState: StateFlow<FridayUiState> = _uiState.asStateFlow()

    init {
        refreshPermissions()
        viewModelScope.launch {
            FridayNativeBridge.ensureInitialized(getApplication())
            val modules = FridayNativeBridge.loadManifestModules()
            val coreRules = FridayNativeBridge.loadRulesByCategory("CORE")
            val initialKnowledge =
                FridayNativeBridge.inspectKnowledge("PIPELINE", "Give me something light.")
            _uiState.update {
                it.copy(
                    modules = modules,
                    categoryRules = coreRules,
                    knowledgeResult = initialKnowledge,
                )
            }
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

    fun selectCategory(category: String) {
        viewModelScope.launch {
            val rules = FridayNativeBridge.loadRulesByCategory(category)
            _uiState.update {
                it.copy(
                    selectedCategory = category,
                    categoryRules = rules,
                )
            }
        }
    }

    fun selectTab(tab: FridayTab) {
        _uiState.update { it.copy(activeTab = tab) }
    }

    fun runKnowledgeQuery(mode: String, query: String) {
        viewModelScope.launch {
            val res = FridayNativeBridge.inspectKnowledge(mode, query)
            _uiState.update {
                it.copy(
                    knowledgeMode = mode,
                    knowledgeQuery = query,
                    knowledgeResult = res,
                )
            }
        }
    }

    fun runDiagnosticProbe(samplePrompt: String) {
        viewModelScope.launch {
            val res = FridayNativeBridge.evaluateDiagnosticUtterance(samplePrompt, 1.0f)
            _uiState.update { it.copy(diagnosticResult = res) }
        }
    }
}
