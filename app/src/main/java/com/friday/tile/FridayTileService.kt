package com.friday.tile

import android.content.Intent
import android.os.Build
import android.service.quicksettings.Tile
import android.service.quicksettings.TileService
import com.example.MainActivity
import com.friday.platform.PermissionCoordinator
import com.friday.service.FridayForegroundService

class FridayTileService : TileService() {

    override fun onStartListening() {
        super.onStartListening()
        syncTileVisualState()
    }

    override fun onClick() {
        super.onClick()
        val currentlyActive = FridayForegroundService.serviceActive.value
        if (currentlyActive) {
            FridayForegroundService.stopService(this)
            updateTile(active = false, subtitle = "Off")
            return
        }

        val perms = PermissionCoordinator.currentState(this)
        if (!perms.recordAudioGranted) {
            updateTile(active = false, subtitle = "Permission needed")
            val intent = Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
                startActivityAndCollapse(
                    android.app.PendingIntent.getActivity(
                        this,
                        0,
                        intent,
                        android.app.PendingIntent.FLAG_UPDATE_CURRENT or android.app.PendingIntent.FLAG_IMMUTABLE,
                    )
                )
            } else {
                @Suppress("DEPRECATION")
                startActivityAndCollapse(intent)
            }
            return
        }

        val started = FridayForegroundService.startService(this)
        if (!started) {
            updateTile(active = false, subtitle = "Tap to recover")
        } else {
            updateTile(active = true, subtitle = "Listening")
        }
    }

    private fun syncTileVisualState() {
        val active = FridayForegroundService.serviceActive.value
        updateTile(active = active, subtitle = if (active) "Listening" else "Off")
    }

    private fun updateTile(active: Boolean, subtitle: String) {
        val tile = qsTile ?: return
        tile.state = if (active) Tile.STATE_ACTIVE else Tile.STATE_INACTIVE
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            tile.subtitle = subtitle
        }
        tile.updateTile()
    }
}
