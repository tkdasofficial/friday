package com.friday.platform

import android.annotation.SuppressLint
import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder
import android.os.Build
import android.os.Process
import com.friday.nativebridge.FridayNativeBridge
import java.util.concurrent.atomic.AtomicBoolean

class AudioPlatformAdapter {
    private val running = AtomicBoolean(false)
    private var captureThread: Thread? = null
    private var playbackThread: Thread? = null
    private var audioManager: AudioManager? = null
    private var focusRequest: AudioFocusRequest? = null

    private val focusListener = AudioManager.OnAudioFocusChangeListener { focusChange ->
        FridayNativeBridge.notifyAudioFocusChanged(focusChange)
    }

    @SuppressLint("MissingPermission")
    fun startAudioSession(context: Context, onError: (String) -> Unit): Boolean {
        if (!running.compareAndSet(false, true)) {
            return true
        }
        val appCtx = context.applicationContext
        val mgr = appCtx.getSystemService(Context.AUDIO_SERVICE) as? AudioManager
        audioManager = mgr
        requestAudioFocus(mgr)

        val sampleRate = 16000
        val captureFrameSamples = 320 // 20 ms at 16 kHz mono
        val playbackChunkSamples = 640 // 40 ms at 16 kHz mono

        val initialRecorder = createInitializedRecorder(sampleRate, captureFrameSamples)
        if (initialRecorder == null) {
            running.set(false)
            abandonAudioFocus()
            onError("AudioRecord initialization failed")
            return false
        }

        val track = createInitializedAudioTrack(sampleRate, playbackChunkSamples)
        if (track == null) {
            runCatching { initialRecorder.release() }
            running.set(false)
            abandonAudioFocus()
            onError("AudioTrack initialization failed")
            return false
        }

        captureThread = Thread({
            Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO)
            val frameBuffer = ShortArray(captureFrameSamples)
            var seq = 0
            var recorder: AudioRecord? = initialRecorder
            var retryCount = 0

            try {
                while (running.get()) {
                    val activeRec = recorder ?: run {
                        if (retryCount >= 3) {
                            onError("AudioRecord could not recover")
                            return@Thread
                        }
                        retryCount++
                        Thread.sleep(250L)
                        val reopened = createInitializedRecorder(sampleRate, captureFrameSamples)
                        if (reopened != null) {
                            recorder = reopened
                            reopened.startRecording()
                            FridayNativeBridge.markAudioDeviceRecovered()
                            retryCount = 0
                        }
                        continue
                    }

                    if (activeRec.recordingState != AudioRecord.RECORDSTATE_RECORDING) {
                        activeRec.startRecording()
                    }

                    val read = activeRec.read(frameBuffer, 0, captureFrameSamples)
                    if (read > 0) {
                        retryCount = 0
                        FridayNativeBridge.pushAudioFrame(
                            samples = frameBuffer,
                            length = read,
                            timestampNs = System.nanoTime(),
                            seq = seq++,
                            sampleRate = sampleRate,
                        )
                    } else if (read < 0 && running.get()) {
                        FridayNativeBridge.notifyAudioDeviceError("AudioRecord read error: $read")
                        runCatching { activeRec.stop() }
                        runCatching { activeRec.release() }
                        recorder = null
                    }
                }
            } catch (t: Throwable) {
                if (running.get()) {
                    FridayNativeBridge.notifyAudioDeviceError(t.message ?: "Capture thread error")
                    onError(t.message ?: "Audio capture stopped unexpectedly")
                }
            } finally {
                recorder?.let {
                    runCatching { it.stop() }
                    runCatching { it.release() }
                }
            }
        }, "FridayAudioCapture").apply { start() }

        playbackThread = Thread({
            Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO)
            val chunkBuffer = ShortArray(playbackChunkSamples)
            try {
                track.play()
                while (running.get()) {
                    val pulled = FridayNativeBridge.pullTtsAudioChunk(chunkBuffer, playbackChunkSamples)
                    when {
                        pulled < 0 -> {
                            // Immediate barge-in / interrupt flush of Android audio hardware buffer
                            runCatching {
                                track.pause()
                                track.flush()
                                track.play()
                            }
                        }
                        pulled > 0 -> {
                            var offset = 0
                            while (offset < pulled && running.get()) {
                                val written = track.write(
                                    chunkBuffer,
                                    offset,
                                    pulled - offset,
                                    AudioTrack.WRITE_BLOCKING,
                                )
                                if (written <= 0) {
                                    break
                                }
                                offset += written
                            }
                        }
                        else -> {
                            Thread.sleep(10L)
                        }
                    }
                }
            } catch (t: Throwable) {
                if (running.get()) {
                    FridayNativeBridge.notifyAudioDeviceError(t.message ?: "Playback thread error")
                }
            } finally {
                runCatching {
                    track.pause()
                    track.flush()
                    track.stop()
                }
                runCatching { track.release() }
            }
        }, "FridayAudioPlayback").apply { start() }

        return true
    }

    fun stopAudioSession() {
        running.set(false)
        captureThread?.join(600)
        captureThread = null
        playbackThread?.join(600)
        playbackThread = null
        abandonAudioFocus()
    }

    @SuppressLint("MissingPermission")
    private fun createInitializedRecorder(sampleRate: Int, frameSamples: Int): AudioRecord? {
        val minBuf = AudioRecord.getMinBufferSize(
            sampleRate,
            AudioFormat.CHANNEL_IN_MONO,
            AudioFormat.ENCODING_PCM_16BIT,
        )
        if (minBuf == AudioRecord.ERROR || minBuf == AudioRecord.ERROR_BAD_VALUE) {
            return null
        }
        val rec = runCatching {
            AudioRecord(
                MediaRecorder.AudioSource.VOICE_COMMUNICATION,
                sampleRate,
                AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT,
                maxOf(minBuf, frameSamples * 4),
            )
        }.getOrNull() ?: return null

        if (rec.state != AudioRecord.STATE_INITIALIZED) {
            rec.release()
            return null
        }
        return rec
    }

    private fun createInitializedAudioTrack(sampleRate: Int, chunkSamples: Int): AudioTrack? {
        val minBuf = AudioTrack.getMinBufferSize(
            sampleRate,
            AudioFormat.CHANNEL_OUT_MONO,
            AudioFormat.ENCODING_PCM_16BIT,
        )
        if (minBuf == AudioTrack.ERROR || minBuf == AudioTrack.ERROR_BAD_VALUE) {
            return null
        }
        val attrs = AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_ASSISTANT)
            .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
            .build()
        val format = AudioFormat.Builder()
            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
            .setSampleRate(sampleRate)
            .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
            .build()

        val track = runCatching {
            AudioTrack.Builder()
                .setAudioAttributes(attrs)
                .setAudioFormat(format)
                .setBufferSizeInBytes(maxOf(minBuf, chunkSamples * 4))
                .setTransferMode(AudioTrack.MODE_STREAM)
                .build()
        }.getOrNull() ?: return null

        if (track.state != AudioTrack.STATE_INITIALIZED) {
            track.release()
            return null
        }
        return track
    }

    private fun requestAudioFocus(mgr: AudioManager?) {
        if (mgr == null) return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val attrs = AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_ASSISTANT)
                .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                .build()
            val req = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(attrs)
                .setWillPauseWhenDucked(false)
                .setOnAudioFocusChangeListener(focusListener)
                .build()
            focusRequest = req
            val res = mgr.requestAudioFocus(req)
            if (res == AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
                FridayNativeBridge.notifyAudioFocusChanged(AudioManager.AUDIOFOCUS_GAIN)
            }
        } else {
            @Suppress("DEPRECATION")
            val res = mgr.requestAudioFocus(
                focusListener,
                AudioManager.STREAM_MUSIC,
                AudioManager.AUDIOFOCUS_GAIN,
            )
            if (res == AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
                FridayNativeBridge.notifyAudioFocusChanged(AudioManager.AUDIOFOCUS_GAIN)
            }
        }
    }

    private fun abandonAudioFocus() {
        val mgr = audioManager ?: return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            focusRequest?.let { mgr.abandonAudioFocusRequest(it) }
            focusRequest = null
        } else {
            @Suppress("DEPRECATION")
            mgr.abandonAudioFocus(focusListener)
        }
    }
}
