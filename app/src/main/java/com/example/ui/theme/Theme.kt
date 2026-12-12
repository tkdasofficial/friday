package com.example.ui.theme

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable

private val FridayColorScheme = darkColorScheme(
    primary = CyanResonance,
    onPrimary = ObsidianBg,
    primaryContainer = ObsidianSurfaceElevated,
    onPrimaryContainer = CyanBright,
    secondary = RosePersona,
    onSecondary = ObsidianBg,
    tertiary = EmeraldVerified,
    background = ObsidianBg,
    onBackground = TextPrimary,
    surface = ObsidianSurface,
    onSurface = TextPrimary,
    surfaceVariant = ObsidianSurfaceElevated,
    onSurfaceVariant = TextSecondary,
    outline = ObsidianBorder,
    error = CrimsonError,
    onError = ObsidianBg,
)

@Composable
fun FridayTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = FridayColorScheme,
        typography = FridayTypography,
        content = content,
    )
}
