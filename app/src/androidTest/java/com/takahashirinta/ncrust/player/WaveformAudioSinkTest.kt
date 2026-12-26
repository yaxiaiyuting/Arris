package com.takahashirinta.ncrust.player

import androidx.media3.common.C
import androidx.media3.common.Format
import androidx.media3.common.MimeTypes
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.audio.AudioSink
import java.lang.reflect.Proxy
import java.nio.ByteBuffer
import java.nio.ByteOrder
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test

@UnstableApi
class WaveformAudioSinkTest {
    @Test fun observesPcmOncePerBufferWithoutChangingTheDecoderInput() {
        val input = ByteBuffer.allocateDirect(4_800).order(ByteOrder.nativeOrder())
        repeat(2_400) { input.putShort(1_024) }
        input.flip()
        var visible = true
        var bars = 0
        var calls = 0
        val realOutput = Proxy.newProxyInstance(AudioSink::class.java.classLoader, arrayOf(AudioSink::class.java)) {
            _, method, args ->
            when (method.name) {
                "handleBuffer" -> {
                    assertSame(input, args!![0])
                    assertEquals(1_024, input.getShort(input.position()).toInt())
                    if (calls++ == 0) {
                        assertEquals(0, input.position())
                        input.position(12)
                        false
                    } else {
                        if (calls == 2) assertEquals(12, input.position())
                        input.position(input.limit())
                        true
                    }
                }
                "configure", "flush", "reset" -> null
                else -> error("Unexpected output call ${method.name}")
            }
        } as AudioSink
        val sink = WaveformAudioSink(realOutput, TransparentWaveformSink(
            enabled = { true }, featuresEnabled = { false }, isVisible = { visible },
            onBar = { _, _, _, _ -> bars++ },
        ))
        val pcm = Format.Builder().setSampleMimeType(MimeTypes.AUDIO_RAW)
            .setPcmEncoding(C.ENCODING_PCM_16BIT).setChannelCount(6).setSampleRate(48_000).build()
        sink.configure(pcm, 0, null)
        assertFalse(sink.handleBuffer(input, 0, 1))
        assertTrue(sink.handleBuffer(input, 0, 1))
        assertEquals(1, bars)
        visible = false
        input.rewind()
        assertTrue(sink.handleBuffer(input, 1_000, 1))
        assertEquals(1, bars)
        visible = true
        sink.flush()
        input.rewind()
        assertTrue(sink.handleBuffer(input, 2_000, 1))
        assertEquals(2, bars)
        sink.configure(pcm.buildUpon().setSampleMimeType(MimeTypes.AUDIO_AAC).build(), 0, null)
        input.rewind()
        assertTrue(sink.handleBuffer(input, 3_000, 1))
        assertEquals(2, bars)
        sink.reset()
        assertEquals(5, calls)
    }
}
