package com.friday.platform

import android.annotation.SuppressLint
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.os.Process
import com.friday.nativebridge.FridayNativeBridge
import java.util.concurrent.atomic.AtomicBoolean

class AudioPlatformAdapter {
    private val running = AtomicBoolean(false)
    private var captureThread: Thread? = null

    @SuppressLint("MissingPermission")
    fun startCapture(onError: (String) -> Unit): Boolean {
        if (!running.compareAndSet(false, true)) {
            return true
        }
        val sampleRate = 16000
        val frameSamples = 320 // 20 ms at 16 kHz mono
        val minBuf = AudioRecord.getMinBufferSize(
            sampleRate,
            AudioFormat.CHANNEL_IN_MONO,
            AudioFormat.ENCODING_PCM_16BIT,
        )
        if (minBuf == AudioRecord.ERROR || minBuf == AudioRecord.ERROR_BAD_VALUE) {
            running.set(false)
            onError("AudioRecord unsupported on device")
            return false
        }

        val recorder = try {
            AudioRecord(
                MediaRecorder.AudioSource.VOICE_COMMUNICATION,
                sampleRate,
                AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT,
                maxOf(minBuf, frameSamples * 4),
            )
        } catch (t: Throwable) {
            running.set(false)
            onError(t.message ?: "AudioRecord creation failed")
            return false
        }

        if (recorder.state != AudioRecord.STATE_INITIALIZED) {
            recorder.release()
            running.set(false)
            onError("AudioRecord failed to initialize")
            return false
        }

        captureThread = Thread({
            Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO)
            val buffer = ShortArray(frameSamples)
            var seq = 0
            try {
                recorder.startRecording()
                while (running.get()) {
                    val read = recorder.read(buffer, 0, frameSamples)
                    if (read > 0) {
                        FridayNativeBridge.pushAudioFrame(
                            samples = buffer,
                            length = read,
                            timestampNs = System.nanoTime(),
                            seq = seq++,
                            sampleRate = sampleRate,
                        )
                    } else if (read < 0) {
                        onError("AudioRecord read error: $read")
                        break
                    }
                }
            } catch (t: Throwable) {
                if (running.get()) {
                    onError(t.message ?: "Audio capture stopped unexpectedly")
                }
            } finally {
                runCatching { recorder.stop() }
                recorder.release()
            }
        }, "FridayAudioCapture").apply { start() }
        return true
    }

    fun stopCapture() {
        running.set(false)
        captureThread?.join(500)
        captureThread = null
    }
}
