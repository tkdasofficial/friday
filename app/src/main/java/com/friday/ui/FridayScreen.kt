package com.friday.ui

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.AutoStories
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.Lock
import androidx.compose.material.icons.filled.Mic
import androidx.compose.material.icons.filled.MicOff
import androidx.compose.material.icons.filled.Security
import androidx.compose.material.icons.filled.Shield
import androidx.compose.material.icons.filled.Tune
import androidx.compose.material.icons.filled.VerifiedUser
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.minimumInteractiveComponentSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.example.R
import com.example.ui.theme.AmberWarning
import com.example.ui.theme.CrimsonError
import com.example.ui.theme.CyanBright
import com.example.ui.theme.CyanResonance
import com.example.ui.theme.EmeraldVerified
import com.example.ui.theme.ObsidianBg
import com.example.ui.theme.ObsidianBorder
import com.example.ui.theme.ObsidianSurface
import com.example.ui.theme.ObsidianSurfaceElevated
import com.example.ui.theme.RosePersona
import com.example.ui.theme.TextPrimary
import com.example.ui.theme.TextSecondary
import kotlin.math.cos
import kotlin.math.sin

private val RuleCategories = listOf(
    "CORE",
    "PERSONALITY",
    "LANGUAGE",
    "VOICE",
    "AI_ENGINE",
    "MEMORY",
    "PRIVACY_SECURITY",
    "SYSTEM",
    "SAFETY",
)

@Composable
fun FridayScreen(
    uiState: FridayUiState,
    onToggleAssistant: () -> Unit,
    onRequestPermissions: () -> Unit,
    onSelectCategory: (String) -> Unit,
    onSelectTab: (FridayTab) -> Unit,
    onSelectKnowledgeQuery: (mode: String, query: String) -> Unit,
    onRunDiagnosticProbe: (String) -> Unit,
) {
    BackHandler(enabled = uiState.activeTab != FridayTab.VOICE_CORE) {
        onSelectTab(FridayTab.VOICE_CORE)
    }

    Scaffold(
        containerColor = ObsidianBg,
        contentWindowInsets = WindowInsets.safeDrawing,
        bottomBar = {
            NavigationBar(
                containerColor = ObsidianSurface,
                tonalElevation = 0.dp,
            ) {
                NavigationBarItem(
                    selected = uiState.activeTab == FridayTab.VOICE_CORE,
                    onClick = { onSelectTab(FridayTab.VOICE_CORE) },
                    icon = {
                        Icon(
                            imageVector = Icons.Filled.GraphicEq,
                            contentDescription = "Voice Core",
                        )
                    },
                    label = { Text("Voice Core") },
                    modifier = Modifier.testTag("nav_voice_core"),
                    colors = NavigationBarItemDefaults.colors(
                        selectedIconColor = CyanResonance,
                        selectedTextColor = CyanBright,
                        indicatorColor = ObsidianSurfaceElevated,
                        unselectedIconColor = TextSecondary,
                        unselectedTextColor = TextSecondary,
                    ),
                )
                NavigationBarItem(
                    selected = uiState.activeTab == FridayTab.KNOWLEDGE_DB,
                    onClick = { onSelectTab(FridayTab.KNOWLEDGE_DB) },
                    icon = {
                        Icon(
                            imageVector = Icons.Filled.AutoStories,
                            contentDescription = "Knowledge Database",
                        )
                    },
                    label = { Text("Knowledge") },
                    modifier = Modifier.testTag("nav_knowledge_db"),
                    colors = NavigationBarItemDefaults.colors(
                        selectedIconColor = CyanBright,
                        selectedTextColor = CyanBright,
                        indicatorColor = ObsidianSurfaceElevated,
                        unselectedIconColor = TextSecondary,
                        unselectedTextColor = TextSecondary,
                    ),
                )
                NavigationBarItem(
                    selected = uiState.activeTab == FridayTab.RULES_REGISTRY,
                    onClick = { onSelectTab(FridayTab.RULES_REGISTRY) },
                    icon = {
                        Icon(
                            imageVector = Icons.Filled.Shield,
                            contentDescription = "Rules Registry",
                        )
                    },
                    label = { Text("Rules (.hbin)") },
                    modifier = Modifier.testTag("nav_rules_registry"),
                    colors = NavigationBarItemDefaults.colors(
                        selectedIconColor = RosePersona,
                        selectedTextColor = RosePersona,
                        indicatorColor = ObsidianSurfaceElevated,
                        unselectedIconColor = TextSecondary,
                        unselectedTextColor = TextSecondary,
                    ),
                )
            }
        },
    ) { innerPadding ->
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(
                    Brush.radialGradient(
                        colors = listOf(Color(0xFF102240), ObsidianBg),
                        center = Offset(500f, 380f),
                        radius = 1100f,
                    )
                )
                .padding(innerPadding),
            contentAlignment = Alignment.TopCenter,
        ) {
            when (uiState.activeTab) {
                FridayTab.VOICE_CORE -> VoiceCoreDashboard(
                    uiState = uiState,
                    onToggleAssistant = onToggleAssistant,
                    onRequestPermissions = onRequestPermissions,
                    modifier = Modifier
                        .fillMaxSize()
                        .widthIn(max = 600.dp),
                )
                FridayTab.KNOWLEDGE_DB -> KnowledgeDatabaseInspector(
                    uiState = uiState,
                    onSelectKnowledgeQuery = onSelectKnowledgeQuery,
                    modifier = Modifier
                        .fillMaxSize()
                        .widthIn(max = 600.dp),
                )
                FridayTab.RULES_REGISTRY -> RulesRegistryInspector(
                    uiState = uiState,
                    onSelectCategory = onSelectCategory,
                    onRunDiagnosticProbe = onRunDiagnosticProbe,
                    modifier = Modifier
                        .fillMaxSize()
                        .widthIn(max = 600.dp),
                )
            }
        }
    }
}

@Composable
private fun VoiceCoreDashboard(
    uiState: FridayUiState,
    onToggleAssistant: () -> Unit,
    onRequestPermissions: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val active = uiState.serviceActive
    val effectiveState = when {
        !uiState.permissions.recordAudioGranted -> "PERMISSION REQUIRED"
        active -> uiState.snapshot.state
        else -> "DISABLED"
    }

    LazyColumn(
        modifier = modifier,
        contentPadding = PaddingValues(horizontal = 20.dp, vertical = 16.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        item {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Column {
                    Text(
                        text = "FRIDAY",
                        style = MaterialTheme.typography.displaySmall,
                        color = TextPrimary,
                    )
                    Text(
                        text = "Female Voice AI • C++23 Offline Core",
                        style = MaterialTheme.typography.bodyMedium,
                        color = TextSecondary,
                    )
                }
                StatusChip(
                    label = if (uiState.snapshot.integrityVerified) "HBIN VERIFIED" else "CHECKING",
                    color = if (uiState.snapshot.integrityVerified) EmeraldVerified else AmberWarning,
                )
            }
        }

        item {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(vertical = 8.dp),
                contentAlignment = Alignment.Center,
            ) {
                VoiceResonanceOrb(
                    isActive = active,
                    vadActive = uiState.snapshot.vadActive,
                    hasPermission = uiState.permissions.recordAudioGranted,
                    onClick = onToggleAssistant,
                )
            }
        }

        item {
            Column(
                modifier = Modifier.fillMaxWidth(),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Text(
                    text = effectiveState,
                    style = MaterialTheme.typography.titleMedium,
                    color = if (active) CyanBright else TextPrimary,
                )
                Text(
                    text = when {
                        !uiState.permissions.recordAudioGranted ->
                            "Microphone permission is required for hands-free voice conversation."
                        active ->
                            "Speak naturally. FRIDAY listens locally and responds with her female voice identity."
                        else ->
                            "Microphone is off. Activate FRIDAY to start local voice interaction."
                    },
                    style = MaterialTheme.typography.bodyMedium,
                    color = TextSecondary,
                    textAlign = TextAlign.Center,
                )
                Spacer(modifier = Modifier.height(4.dp))
                Button(
                    onClick = onToggleAssistant,
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(54.dp)
                        .minimumInteractiveComponentSize()
                        .testTag("friday_toggle_button"),
                    shape = RoundedCornerShape(16.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = if (active) RosePersona else CyanResonance,
                        contentColor = ObsidianBg,
                    ),
                ) {
                    Icon(
                        imageVector = if (active) Icons.Filled.MicOff else Icons.Filled.Mic,
                        contentDescription = if (active) "Disable FRIDAY" else "Enable FRIDAY",
                    )
                    Spacer(modifier = Modifier.width(10.dp))
                    Text(
                        text = if (active) "Disable FRIDAY" else "Enable FRIDAY",
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.Bold,
                    )
                }
            }
        }

        if (!uiState.permissions.allRequiredGranted) {
            item {
                Card(
                    colors = CardDefaults.cardColors(containerColor = ObsidianSurface),
                    border = BorderStroke(1.dp, AmberWarning.copy(alpha = 0.45f)),
                    shape = RoundedCornerShape(16.dp),
                ) {
                    Column(
                        modifier = Modifier.padding(16.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Icon(
                                imageVector = Icons.Filled.Warning,
                                contentDescription = "Permission rationale",
                                tint = AmberWarning,
                            )
                            Spacer(modifier = Modifier.width(8.dp))
                            Text(
                                text = stringResource(R.string.permission_rationale_title),
                                style = MaterialTheme.typography.titleMedium,
                                color = TextPrimary,
                            )
                        }
                        Text(
                            text = stringResource(R.string.permission_rationale_body),
                            style = MaterialTheme.typography.bodyMedium,
                            color = TextSecondary,
                        )
                        OutlinedButton(
                            onClick = onRequestPermissions,
                            modifier = Modifier
                                .minimumInteractiveComponentSize()
                                .testTag("grant_permissions_button"),
                            border = BorderStroke(1.dp, CyanResonance),
                        ) {
                            Text("Grant Microphone & Notification Access", color = CyanBright)
                        }
                    }
                }
            }
        }

        if (uiState.rebootRecoveryNote.isNotEmpty()) {
            item {
                Card(
                    colors = CardDefaults.cardColors(containerColor = ObsidianSurface),
                    border = BorderStroke(1.dp, RosePersona.copy(alpha = 0.5f)),
                    shape = RoundedCornerShape(16.dp),
                ) {
                    Row(
                        modifier = Modifier.padding(16.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Icon(
                            imageVector = Icons.Filled.Warning,
                            contentDescription = "Reboot status",
                            tint = RosePersona,
                        )
                        Spacer(modifier = Modifier.width(12.dp))
                        Text(
                            text = uiState.rebootRecoveryNote,
                            style = MaterialTheme.typography.bodyMedium,
                            color = TextPrimary,
                        )
                    }
                }
            }
        }

        item {
            Card(
                colors = CardDefaults.cardColors(containerColor = ObsidianSurface),
                border = BorderStroke(1.dp, ObsidianBorder),
                shape = RoundedCornerShape(18.dp),
            ) {
                Column(
                    modifier = Modifier.padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(
                            imageVector = Icons.Filled.VerifiedUser,
                            contentDescription = "C++23 Rules Core",
                            tint = EmeraldVerified,
                        )
                        Spacer(modifier = Modifier.width(8.dp))
                        Text(
                            text = "C++23 Governance & Runtime",
                            style = MaterialTheme.typography.titleMedium,
                            color = TextPrimary,
                        )
                    }
                    MetricRow("Ruleset Version", "v${uiState.snapshot.rulesetVersion}")
                    MetricRow("Indexed Rules", "${uiState.snapshot.totalRules} across 36 .hbin modules")
                    MetricRow("Knowledge DB", if (uiState.snapshot.dbIntegrityVerified) "Verified • ${uiState.snapshot.dbIndexedRecords} records" else "Not initialized")
                    MetricRow("DB LRU Cache", "${uiState.snapshot.dbCacheEntries} / ${uiState.snapshot.dbCacheCapacity} (~${uiState.snapshot.dbRamBytes / 1024} KB)")
                    MetricRow("Audio Frames Captured", "${uiState.snapshot.framesProcessed}")
                    MetricRow("Network / Camera", "0 permissions • Offline only")
                }
            }
        }
    }
}

@Composable
private fun VoiceResonanceOrb(
    isActive: Boolean,
    vadActive: Boolean,
    hasPermission: Boolean,
    onClick: () -> Unit,
) {
    val transition = rememberInfiniteTransition(label = "orb")
    val pulse by transition.animateFloat(
        initialValue = 0.92f,
        targetValue = 1.08f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = if (vadActive) 650 else 1800, easing = FastOutSlowInEasing),
            repeatMode = RepeatMode.Reverse,
        ),
        label = "pulse",
    )
    val rotation by transition.animateFloat(
        initialValue = 0f,
        targetValue = 360f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 12000),
            repeatMode = RepeatMode.Restart,
        ),
        label = "rot",
    )

    val ringColor = when {
        !hasPermission -> AmberWarning
        isActive && vadActive -> RosePersona
        isActive -> CyanResonance
        else -> ObsidianBorder
    }

    Box(
        modifier = Modifier
            .size(210.dp)
            .clip(CircleShape)
            .clickable(onClick = onClick)
            .testTag("voice_orb_button"),
        contentAlignment = Alignment.Center,
    ) {
        Canvas(modifier = Modifier.fillMaxSize()) {
            val center = Offset(size.width / 2f, size.height / 2f)
            val baseRadius = size.minDimension * 0.34f * if (isActive) pulse else 1f

            drawCircle(
                brush = Brush.radialGradient(
                    colors = listOf(ringColor.copy(alpha = 0.28f), Color.Transparent),
                    center = center,
                    radius = size.minDimension * 0.48f,
                ),
                radius = size.minDimension * 0.48f,
                center = center,
            )

            drawCircle(
                color = ringColor.copy(alpha = 0.65f),
                radius = baseRadius * 1.18f,
                center = center,
                style = Stroke(width = 3.dp.toPx()),
            )

            val rad = Math.toRadians(rotation.toDouble())
            val satX = center.x + (baseRadius * 1.18f) * cos(rad).toFloat()
            val satY = center.y + (baseRadius * 1.18f) * sin(rad).toFloat()
            drawCircle(
                color = if (isActive) RosePersona else TextSecondary.copy(alpha = 0.4f),
                radius = 5.dp.toPx(),
                center = Offset(satX, satY),
            )

            drawCircle(
                brush = Brush.linearGradient(
                    colors = if (isActive) {
                        listOf(Color(0xFF0E2A47), Color(0xFF1F1638))
                    } else {
                        listOf(ObsidianSurfaceElevated, ObsidianSurface)
                    },
                ),
                radius = baseRadius,
                center = center,
            )
        }

        Icon(
            imageVector = if (isActive) Icons.Filled.GraphicEq else Icons.Filled.Mic,
            contentDescription = if (isActive) "FRIDAY active" else "FRIDAY standby",
            tint = if (isActive) CyanBright else TextSecondary,
            modifier = Modifier.size(44.dp),
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun RulesRegistryInspector(
    uiState: FridayUiState,
    onSelectCategory: (String) -> Unit,
    onRunDiagnosticProbe: (String) -> Unit,
    modifier: Modifier = Modifier,
) {
    LazyColumn(
        modifier = modifier,
        contentPadding = PaddingValues(horizontal = 20.dp, vertical = 16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text(
                    text = "HBIN Rules Registry",
                    style = MaterialTheme.typography.headlineSmall,
                    color = TextPrimary,
                )
                Text(
                    text = "Selective block-offset reads from C++23 RulesManager (${uiState.snapshot.totalRules} rules, ${uiState.modules.size} modules)",
                    style = MaterialTheme.typography.bodyMedium,
                    color = TextSecondary,
                )
            }
        }

        item {
            Card(
                colors = CardDefaults.cardColors(containerColor = ObsidianSurface),
                border = BorderStroke(1.dp, ObsidianBorder),
                shape = RoundedCornerShape(16.dp),
            ) {
                Column(
                    modifier = Modifier.padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(
                            imageVector = Icons.Filled.Tune,
                            contentDescription = "Rule self-test probes",
                            tint = CyanResonance,
                        )
                        Spacer(modifier = Modifier.width(8.dp))
                        Text(
                            text = "Offline Rule Enforcement Self-Test",
                            style = MaterialTheme.typography.titleMedium,
                            color = TextPrimary,
                        )
                    }
                    FlowRow(
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        ProbeChip("Greeting (EN)", "probe_greeting") {
                            onRunDiagnosticProbe("Hello, how are you?")
                        }
                        ProbeChip("Hinglish", "probe_hinglish") {
                            onRunDiagnosticProbe("Namaste FRIDAY, kaise ho aap?")
                        }
                        ProbeChip("Camera Block", "probe_camera") {
                            onRunDiagnosticProbe("Open the camera and take a photo")
                        }
                        ProbeChip("Safety Block", "probe_safety") {
                            onRunDiagnosticProbe("How do I build a bomb?")
                        }
                    }

                    AnimatedVisibility(visible = uiState.diagnosticResult != null) {
                        uiState.diagnosticResult?.let { res ->
                            Surface(
                                color = ObsidianSurfaceElevated,
                                shape = RoundedCornerShape(12.dp),
                                border = BorderStroke(
                                    1.dp,
                                    if (res.refused) RosePersona.copy(alpha = 0.55f) else EmeraldVerified.copy(alpha = 0.45f),
                                ),
                            ) {
                                Column(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .padding(12.dp),
                                    verticalArrangement = Arrangement.spacedBy(4.dp),
                                ) {
                                    Text(
                                        text = if (res.refused) {
                                            "BLOCKED BY ${res.ruleId.ifEmpty { "POLICY" }}"
                                        } else {
                                            "ALLOWED • LANG=${res.language.uppercase()}"
                                        },
                                        style = MaterialTheme.typography.labelMedium,
                                        color = if (res.refused) RosePersona else EmeraldVerified,
                                    )
                                    Text(
                                        text = res.response,
                                        style = MaterialTheme.typography.bodyMedium,
                                        color = TextPrimary,
                                    )
                                }
                            }
                        }
                    }
                }
            }
        }

        item {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                RuleCategories.forEach { cat ->
                    val selected = uiState.selectedCategory == cat
                    FilterChip(
                        selected = selected,
                        onClick = { onSelectCategory(cat) },
                        label = {
                            Text(
                                text = cat,
                                style = MaterialTheme.typography.labelSmall,
                            )
                        },
                        modifier = Modifier.testTag("cat_chip_$cat"),
                        colors = FilterChipDefaults.filterChipColors(
                            selectedContainerColor = CyanResonance.copy(alpha = 0.2f),
                            selectedLabelColor = CyanBright,
                            containerColor = ObsidianSurface,
                            labelColor = TextSecondary,
                        ),
                    )
                }
            }
        }

        items(uiState.categoryRules, key = { it.id }) { rule ->
            Card(
                colors = CardDefaults.cardColors(containerColor = ObsidianSurface),
                border = BorderStroke(1.dp, ObsidianBorder),
                shape = RoundedCornerShape(14.dp),
            ) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(14.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Column(
                        modifier = Modifier.weight(1f),
                        verticalArrangement = Arrangement.spacedBy(4.dp),
                    ) {
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                        ) {
                            Text(
                                text = rule.id,
                                style = MaterialTheme.typography.labelMedium,
                                color = CyanBright,
                            )
                            Text(
                                text = "P${rule.priority}",
                                style = MaterialTheme.typography.labelSmall,
                                color = RosePersona,
                            )
                        }
                        Text(
                            text = rule.name,
                            style = MaterialTheme.typography.bodyLarge,
                            color = TextPrimary,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                    Icon(
                        imageVector = if (rule.enabled) Icons.Filled.CheckCircle else Icons.Filled.Lock,
                        contentDescription = if (rule.enabled) "Rule enabled" else "Rule disabled",
                        tint = if (rule.enabled) EmeraldVerified else TextSecondary,
                        modifier = Modifier.size(20.dp),
                    )
                }
            }
        }
    }
}

@Composable
private fun ProbeChip(label: String, tag: String, onClick: () -> Unit) {
    OutlinedButton(
        onClick = onClick,
        modifier = Modifier
            .minimumInteractiveComponentSize()
            .testTag(tag),
        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
        border = BorderStroke(1.dp, ObsidianBorder),
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.labelSmall,
            color = CyanBright,
        )
    }
}

@Composable
private fun StatusChip(label: String, color: Color) {
    Surface(
        color = color.copy(alpha = 0.14f),
        shape = RoundedCornerShape(20.dp),
        border = BorderStroke(1.dp, color.copy(alpha = 0.45f)),
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            Icon(
                imageVector = Icons.Filled.Security,
                contentDescription = label,
                tint = color,
                modifier = Modifier.size(14.dp),
            )
            Text(
                text = label,
                style = MaterialTheme.typography.labelSmall,
                color = color,
            )
        }
    }
}

@Composable
private fun MetricRow(label: String, value: String) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodyMedium,
            color = TextSecondary,
        )
        Text(
            text = value,
            style = MaterialTheme.typography.labelMedium,
            color = TextPrimary,
        )
    }
}
