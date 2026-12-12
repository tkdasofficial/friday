package com.friday.ui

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
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.Mic
import androidx.compose.material.icons.filled.MicOff
import androidx.compose.material.icons.filled.RecordVoiceOver
import androidx.compose.material.icons.filled.Security
import androidx.compose.material.icons.filled.VerifiedUser
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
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

@Composable
fun FridayScreen(
    uiState: FridayUiState,
    onToggleAssistant: () -> Unit,
    onRequestPermissions: () -> Unit,
) {
    val active = uiState.serviceActive
    val voiceState = uiState.snapshot.voiceState
    val effectiveStatus = when {
        !uiState.permissions.recordAudioGranted -> stringResource(R.string.state_permission_required)
        active && voiceState != "IDLE" -> voiceState.replace('_', ' ')
        active -> uiState.snapshot.state.replace('_', ' ')
        uiState.snapshot.lastErrorCode != "OK" && uiState.snapshot.state == "ERROR" ->
            stringResource(R.string.state_error)
        else -> stringResource(R.string.state_disabled)
    }

    val isSpeaking = active && (uiState.snapshot.ttsActive || voiceState == "SPEAKING" || voiceState == "SYNTHESIZING")
    val isRecovering = active && voiceState == "RECOVERING"

    Scaffold(
        containerColor = ObsidianBg,
        contentWindowInsets = WindowInsets.safeDrawing,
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
            LazyColumn(
                modifier = Modifier
                    .fillMaxSize()
                    .widthIn(max = 560.dp),
                contentPadding = PaddingValues(horizontal = 24.dp, vertical = 16.dp),
                verticalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                item {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Column {
                            Text(
                                text = stringResource(R.string.app_name),
                                style = MaterialTheme.typography.displaySmall,
                                color = TextPrimary,
                            )
                            Text(
                                text = stringResource(R.string.voice_subtitle),
                                style = MaterialTheme.typography.bodyMedium,
                                color = TextSecondary,
                            )
                        }
                        val ready = uiState.snapshot.rulesReady && uiState.snapshot.dbReady
                        StatusChip(
                            label = if (ready) {
                                stringResource(R.string.badge_offline_ready)
                            } else {
                                stringResource(R.string.badge_initializing)
                            },
                            color = if (ready) EmeraldVerified else AmberWarning,
                        )
                    }
                }

                item {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(vertical = 4.dp),
                        contentAlignment = Alignment.Center,
                    ) {
                        VoiceResonanceOrb(
                            isActive = active,
                            isSpeaking = isSpeaking,
                            isRecovering = isRecovering,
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
                        verticalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        Text(
                            text = effectiveStatus,
                            style = MaterialTheme.typography.titleLarge,
                            color = when {
                                isSpeaking -> RosePersona
                                isRecovering -> AmberWarning
                                active -> CyanBright
                                else -> TextPrimary
                            },
                            modifier = Modifier.testTag("voice_status_label"),
                        )
                        Text(
                            text = when {
                                !uiState.permissions.recordAudioGranted ->
                                    stringResource(R.string.status_hint_permission)
                                isSpeaking ->
                                    stringResource(R.string.status_hint_speaking)
                                isRecovering ->
                                    stringResource(R.string.status_hint_recovering)
                                active ->
                                    stringResource(R.string.status_hint_listening)
                                else ->
                                    stringResource(R.string.status_hint_disabled)
                            },
                            style = MaterialTheme.typography.bodyMedium,
                            color = TextSecondary,
                            textAlign = TextAlign.Center,
                        )

                        Spacer(modifier = Modifier.height(8.dp))

                        Button(
                            onClick = onToggleAssistant,
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(56.dp)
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
                                contentDescription = if (active) {
                                    stringResource(R.string.action_disable_friday)
                                } else {
                                    stringResource(R.string.action_enable_friday)
                                },
                            )
                            Spacer(modifier = Modifier.width(10.dp))
                            Text(
                                text = if (active) {
                                    stringResource(R.string.action_disable_friday)
                                } else {
                                    stringResource(R.string.action_enable_friday)
                                },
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
                                verticalArrangement = Arrangement.spacedBy(10.dp),
                            ) {
                                Row(verticalAlignment = Alignment.CenterVertically) {
                                    Icon(
                                        imageVector = Icons.Filled.Warning,
                                        contentDescription = stringResource(R.string.permission_rationale_title),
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
                                    Text(
                                        text = stringResource(R.string.action_grant_permissions),
                                        color = CyanBright,
                                    )
                                }
                            }
                        }
                    }
                }

                if (uiState.rebootRecoveryNote.isNotEmpty()) {
                    item {
                        Card(
                            colors = CardDefaults.cardColors(containerColor = ObsidianSurface),
                            border = BorderStroke(1.dp, CrimsonError.copy(alpha = 0.45f)),
                            shape = RoundedCornerShape(16.dp),
                        ) {
                            Row(
                                modifier = Modifier.padding(16.dp),
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                Icon(
                                    imageVector = Icons.Filled.Warning,
                                    contentDescription = stringResource(R.string.recovery_notice_desc),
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
                                    contentDescription = stringResource(R.string.privacy_card_title),
                                    tint = EmeraldVerified,
                                )
                                Spacer(modifier = Modifier.width(8.dp))
                                Text(
                                    text = stringResource(R.string.privacy_card_title),
                                    style = MaterialTheme.typography.titleMedium,
                                    color = TextPrimary,
                                )
                            }
                            PrivacyRow(
                                label = stringResource(R.string.privacy_row_mic),
                                value = if (active) {
                                    stringResource(R.string.privacy_val_mic_active)
                                } else {
                                    stringResource(R.string.privacy_val_mic_off)
                                },
                            )
                            PrivacyRow(
                                label = stringResource(R.string.privacy_row_mode),
                                value = stringResource(R.string.privacy_val_mode),
                            )
                            PrivacyRow(
                                label = stringResource(R.string.privacy_row_permissions),
                                value = stringResource(R.string.privacy_val_permissions),
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun VoiceResonanceOrb(
    isActive: Boolean,
    isSpeaking: Boolean,
    isRecovering: Boolean,
    vadActive: Boolean,
    hasPermission: Boolean,
    onClick: () -> Unit,
) {
    val transition = rememberInfiniteTransition(label = "voice_orb")
    val pulse by transition.animateFloat(
        initialValue = 0.92f,
        targetValue = 1.09f,
        animationSpec = infiniteRepeatable(
            animation = tween(
                durationMillis = when {
                    isSpeaking -> 550
                    vadActive -> 650
                    else -> 1800
                },
                easing = FastOutSlowInEasing,
            ),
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
        label = "orbit",
    )

    val ringColor = when {
        !hasPermission || isRecovering -> AmberWarning
        isSpeaking -> RosePersona
        isActive && vadActive -> RosePersona
        isActive -> CyanResonance
        else -> ObsidianBorder
    }

    Box(
        modifier = Modifier
            .size(184.dp)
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
                color = ringColor.copy(alpha = 0.70f),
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
            imageVector = when {
                isSpeaking -> Icons.Filled.RecordVoiceOver
                isActive -> Icons.Filled.GraphicEq
                else -> Icons.Filled.Mic
            },
            contentDescription = if (isActive) {
                stringResource(R.string.orb_desc_active)
            } else {
                stringResource(R.string.orb_desc_standby)
            },
            tint = when {
                isSpeaking -> RosePersona
                isActive -> CyanBright
                else -> TextSecondary
            },
            modifier = Modifier.size(46.dp),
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
private fun PrivacyRow(label: String, value: String) {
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
