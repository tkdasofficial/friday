package com.friday.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.AutoStories
import androidx.compose.material.icons.filled.Translate
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.minimumInteractiveComponentSize
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.dp
import com.friday.nativebridge.KnowledgeInspectionResult
import com.example.ui.theme.AmberWarning
import com.example.ui.theme.CyanBright
import com.example.ui.theme.CyanResonance
import com.example.ui.theme.EmeraldVerified
import com.example.ui.theme.ObsidianBorder
import com.example.ui.theme.ObsidianSurface
import com.example.ui.theme.ObsidianSurfaceElevated
import com.example.ui.theme.RosePersona
import com.example.ui.theme.TextPrimary
import com.example.ui.theme.TextSecondary

private val KnowledgeModes = listOf(
    "PIPELINE" to "Pipeline",
    "VOCABULARY" to "Vocabulary",
    "GRAMMAR" to "Grammar",
    "SEMANTICS" to "Semantics",
    "DIALOGUE" to "Dialogue",
    "MULTILINGUAL" to "Multilingual",
)

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun KnowledgeDatabaseInspector(
    uiState: FridayUiState,
    onSelectKnowledgeQuery: (mode: String, query: String) -> Unit,
    modifier: Modifier = Modifier,
) {
    val kb = uiState.snapshot
    LazyColumn(
        modifier = modifier,
        contentPadding = PaddingValues(horizontal = 20.dp, vertical = 16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(
                        imageVector = Icons.Filled.AutoStories,
                        contentDescription = "Conversational Knowledge Database",
                        tint = CyanBright,
                    )
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(
                        text = "Conversational Knowledge DB",
                        style = MaterialTheme.typography.headlineSmall,
                        color = TextPrimary,
                    )
                }
                Text(
                    text = "Offline HBIN v1.0 • ${kb.dbIndexedRecords} indexed records • Bounded cache ${kb.dbCacheEntries}/${kb.dbCacheCapacity} (~${kb.dbRamBytes / 1024} KB)",
                    style = MaterialTheme.typography.bodyMedium,
                    color = TextSecondary,
                )
            }
        }

        item {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                KnowledgeModes.forEach { (mode, label) ->
                    val defaultQuery = when (mode) {
                        "PIPELINE" -> "Mujhe water chahiye."
                        "VOCABULARY" -> "light"
                        "GRAMMAR" -> "hi"
                        "SEMANTICS" -> ""
                        "DIALOGUE" -> "DLG-HI-001"
                        else -> ""
                    }
                    FilterChip(
                        selected = uiState.knowledgeMode == mode,
                        onClick = { onSelectKnowledgeQuery(mode, defaultQuery) },
                        label = { Text(label, style = MaterialTheme.typography.labelSmall) },
                        modifier = Modifier.testTag("kb_mode_$mode"),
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
                            imageVector = Icons.Filled.Translate,
                            contentDescription = "Linguistic preset probes",
                            tint = RosePersona,
                        )
                        Spacer(modifier = Modifier.width(8.dp))
                        Text(
                            text = "Preset Linguistic Probes (EN / HI / Hinglish)",
                            style = MaterialTheme.typography.titleMedium,
                            color = TextPrimary,
                        )
                    }
                    FlowRow(
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        KnowledgePresetChip("Ambiguous: light", "kb_preset_light") {
                            onSelectKnowledgeQuery("PIPELINE", "Give me something light.")
                        }
                        KnowledgePresetChip("Hindi: पानी", "kb_preset_hindi") {
                            onSelectKnowledgeQuery("PIPELINE", "मुझे पानी चाहिए।")
                        }
                        KnowledgePresetChip("Hinglish Switch", "kb_preset_hinglish") {
                            onSelectKnowledgeQuery("PIPELINE", "Mujhe water chahiye.")
                        }
                        KnowledgePresetChip("Lookup: उत्तर", "kb_preset_uttar") {
                            onSelectKnowledgeQuery("VOCABULARY", "उत्तर")
                        }
                        KnowledgePresetChip("Hindi Grammar", "kb_preset_hi_grammar") {
                            onSelectKnowledgeQuery("GRAMMAR", "hi")
                        }
                        KnowledgePresetChip("Multi-Turn HI", "kb_preset_dlg_hi") {
                            onSelectKnowledgeQuery("DIALOGUE", "DLG-HI-001")
                        }
                    }
                }
            }
        }

        uiState.knowledgeResult?.let { res ->
            if (res.mode == "PIPELINE") {
                item {
                    PipelineResultCard(res = res, query = uiState.knowledgeQuery)
                }
            } else {
                items(res.items, key = { it.id }) { item ->
                    Card(
                        colors = CardDefaults.cardColors(containerColor = ObsidianSurface),
                        border = BorderStroke(1.dp, ObsidianBorder),
                        shape = RoundedCornerShape(14.dp),
                    ) {
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(14.dp),
                            verticalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                Text(
                                    text = item.id,
                                    style = MaterialTheme.typography.labelMedium,
                                    color = CyanBright,
                                )
                                Surface(
                                    color = if (item.badge == "SYNTHETIC") {
                                        AmberWarning.copy(alpha = 0.16f)
                                    } else {
                                        EmeraldVerified.copy(alpha = 0.16f)
                                    },
                                    shape = RoundedCornerShape(8.dp),
                                ) {
                                    Text(
                                        text = item.badge,
                                        style = MaterialTheme.typography.labelSmall,
                                        color = if (item.badge == "SYNTHETIC") AmberWarning else EmeraldVerified,
                                        modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp),
                                    )
                                }
                            }
                            Text(
                                text = item.title,
                                style = MaterialTheme.typography.titleMedium,
                                color = TextPrimary,
                            )
                            Text(
                                text = item.subtitle,
                                style = MaterialTheme.typography.labelSmall,
                                color = RosePersona,
                            )
                            if (item.detail.isNotEmpty()) {
                                Text(
                                    text = item.detail,
                                    style = MaterialTheme.typography.bodyMedium,
                                    color = TextSecondary,
                                )
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun PipelineResultCard(res: KnowledgeInspectionResult, query: String) {
    Card(
        colors = CardDefaults.cardColors(containerColor = ObsidianSurfaceElevated),
        border = BorderStroke(1.dp, CyanResonance.copy(alpha = 0.45f)),
        shape = RoundedCornerShape(16.dp),
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Text(
                text = "Language Understanding Pipeline (C++23)",
                style = MaterialTheme.typography.titleMedium,
                color = CyanBright,
            )
            Text(
                text = "Input: \"$query\"",
                style = MaterialTheme.typography.bodyMedium,
                color = TextPrimary,
            )
            PipelineRow("Detected Language", res.pipelineLanguage.uppercase())
            PipelineRow("Script", res.pipelineScript)
            PipelineRow("Intent", res.pipelineIntent)
            PipelineRow("Graphemes / Tokens", "${res.pipelineGraphemeCount} graphemes • ${res.pipelineTokenCount} tokens")
            PipelineRow(
                "DB Hits (Lex/Morph/Sem)",
                "${res.pipelineLexMatches} / ${res.pipelineMorphMatches} / ${res.pipelineSemanticMatches}",
            )
            PipelineRow("Ambiguous", if (res.pipelineAmbiguous) "Yes (Clarification needed)" else "No")
            if (res.pipelineClarification.isNotEmpty()) {
                Text(
                    text = "Clarification: ${res.pipelineClarification}",
                    style = MaterialTheme.typography.bodyMedium,
                    color = AmberWarning,
                )
            }
        }
    }
}

@Composable
private fun PipelineRow(label: String, value: String) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(text = label, style = MaterialTheme.typography.bodyMedium, color = TextSecondary)
        Text(text = value, style = MaterialTheme.typography.labelMedium, color = TextPrimary)
    }
}

@Composable
private fun KnowledgePresetChip(label: String, tag: String, onClick: () -> Unit) {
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
