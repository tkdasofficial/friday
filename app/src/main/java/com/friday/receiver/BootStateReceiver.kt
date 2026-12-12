package com.friday.receiver

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.os.Build
import com.friday.platform.FridayPreferences
import com.friday.platform.PermissionCoordinator
import com.friday.service.FridayForegroundService
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch

class BootStateReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent?) {
        if (intent?.action != Intent.ACTION_BOOT_COMPLETED) return
        val pendingResult = goAsync()
        CoroutineScope(Dispatchers.IO).launch {
            try {
                val prefs = FridayPreferences.read(context)
                if (!prefs.desiredEnabled) {
                    return@launch
                }
                val perms = PermissionCoordinator.currentState(context)
                if (!perms.recordAudioGranted) {
                    FridayPreferences.setRebootRecoveryNote(
                        context,
                        "Device rebooted: microphone permission is required before restarting FRIDAY.",
                    )
                    return@launch
                }
                // Android 14+ restricts unattended microphone FGS start from BOOT_COMPLETED.
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
                    FridayPreferences.setRebootRecoveryNote(
                        context,
                        "Device rebooted: Android background microphone rules require tapping Enable to resume.",
                    )
                    return@launch
                }
                val started = FridayForegroundService.startService(context)
                if (!started) {
                    FridayPreferences.setRebootRecoveryNote(
                        context,
                        "Device rebooted: background service start was restricted. Tap Enable to resume.",
                    )
                }
            } finally {
                pendingResult.finish()
            }
        }
    }
}
