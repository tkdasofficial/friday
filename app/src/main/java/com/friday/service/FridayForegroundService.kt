package com.friday.service

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.service.quicksettings.TileService
import androidx.core.app.NotificationCompat
import com.example.MainActivity
import com.example.R
import com.friday.nativebridge.FridayNativeBridge
import com.friday.platform.AudioPlatformAdapter
import com.friday.platform.FridayPreferences
import com.friday.platform.PermissionCoordinator
import com.friday.tile.FridayTileService
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

class FridayForegroundService : Service() {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val audioAdapter = AudioPlatformAdapter()
    private var snapshotTickerStarted = false

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            stopAssistant()
            return START_NOT_STICKY
        }
        startAssistant()
        return START_STICKY
    }

    private fun startAssistant() {
        val perms = PermissionCoordinator.currentState(this)
        if (!perms.recordAudioGranted) {
            _serviceActive.value = false
            requestTileUpdate(this)
            stopSelf()
            return
        }

        ensureNotificationChannel()
        val notification = buildNotification()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            startForeground(
                NOTIFICATION_ID,
                notification,
                ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE,
            )
        } else {
            startForeground(NOTIFICATION_ID, notification)
        }

        scope.launch {
            val initCode = FridayNativeBridge.ensureInitialized(applicationContext)
            if (initCode != 0) {
                stopAssistant()
                return@launch
            }
            val startCode = FridayNativeBridge.startNative(
                micGranted = perms.recordAudioGranted,
                fgsEligible = true,
            )
            if (startCode != 0) {
                stopAssistant()
                return@launch
            }
            val audioOk = audioAdapter.startAudioSession(applicationContext) { _ ->
                scope.launch { stopAssistant() }
            }
            if (!audioOk) {
                FridayNativeBridge.stopNative()
                stopAssistant()
                return@launch
            }

            _serviceActive.value = true
            FridayPreferences.setDesiredEnabled(applicationContext, true)
            requestTileUpdate(applicationContext)
            startSnapshotTicker()
        }
    }

    private fun startSnapshotTicker() {
        if (snapshotTickerStarted) return
        snapshotTickerStarted = true
        scope.launch(Dispatchers.Default) {
            while (isActive && _serviceActive.value) {
                FridayNativeBridge.refreshSnapshot()
                delay(250L)
            }
        }
    }

    private fun stopAssistant() {
        audioAdapter.stopAudioSession()
        FridayNativeBridge.stopNative()
        _serviceActive.value = false
        scope.launch {
            FridayPreferences.setDesiredEnabled(applicationContext, false)
            requestTileUpdate(applicationContext)
        }
        stopForeground(STOP_FOREGROUND_REMOVE)
        stopSelf()
    }

    override fun onDestroy() {
        audioAdapter.stopAudioSession()
        FridayNativeBridge.stopNative()
        _serviceActive.value = false
        requestTileUpdate(applicationContext)
        scope.cancel()
        super.onDestroy()
    }

    private fun ensureNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val mgr = getSystemService(NotificationManager::class.java)
            val channel = NotificationChannel(
                CHANNEL_ID,
                getString(R.string.notification_channel_name),
                NotificationManager.IMPORTANCE_LOW,
            ).apply {
                description = getString(R.string.notification_channel_description)
                setShowBadge(false)
            }
            mgr.createNotificationChannel(channel)
        }
    }

    private fun buildNotification(): Notification {
        val openIntent = PendingIntent.getActivity(
            this,
            0,
            Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )
        val stopIntent = PendingIntent.getService(
            this,
            1,
            Intent(this, FridayForegroundService::class.java).setAction(ACTION_STOP),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )
        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setSmallIcon(R.drawable.ic_friday_tile)
            .setContentTitle(getString(R.string.notification_title_listening))
            .setContentText(getString(R.string.notification_body_listening))
            .setContentIntent(openIntent)
            .setOngoing(true)
            .addAction(0, getString(R.string.action_disable), stopIntent)
            .build()
    }

    companion object {
        const val CHANNEL_ID = "friday_listening_channel"
        const val NOTIFICATION_ID = 1001
        const val ACTION_START = "com.friday.action.START"
        const val ACTION_STOP = "com.friday.action.STOP"

        private val _serviceActive = MutableStateFlow(false)
        val serviceActive: StateFlow<Boolean> = _serviceActive.asStateFlow()

        fun startService(context: Context): Boolean {
            val perms = PermissionCoordinator.currentState(context)
            if (!perms.recordAudioGranted) return false
            val intent = Intent(context, FridayForegroundService::class.java).setAction(ACTION_START)
            return runCatching {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    context.startForegroundService(intent)
                } else {
                    context.startService(intent)
                }
                true
            }.getOrDefault(false)
        }

        fun stopService(context: Context) {
            val intent = Intent(context, FridayForegroundService::class.java).setAction(ACTION_STOP)
            runCatching { context.startService(intent) }
        }

        fun requestTileUpdate(context: Context) {
            runCatching {
                TileService.requestListeningState(
                    context,
                    ComponentName(context, FridayTileService::class.java),
                )
            }
        }
    }
}
