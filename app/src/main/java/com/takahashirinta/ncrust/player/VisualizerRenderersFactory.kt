/*
 * Ncrust —— ncm 第三方客户端
 * 原始代码 Copyright (c) 2026 Takahashi_Rinta，以 MIT 许可发布（全文见仓库根目录 LICENSE-MIT）。
 *
 * 本文件属于本 Fork（Arris，https://github.com/yaxiaiyuting/Arris）的修改部分，
 * Copyright (c) 2026 yaxiaiyuting，以 GPLv3 许可分发；本 Fork 整体以 GPLv3 分发。
 */

package com.takahashirinta.ncrust.player

import android.content.Context
import androidx.media3.common.Format
import androidx.media3.common.MimeTypes
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.DefaultRenderersFactory
import androidx.media3.exoplayer.audio.AudioSink
import androidx.media3.exoplayer.audio.DefaultAudioSink
import androidx.media3.exoplayer.audio.ForwardingAudioSink
import java.nio.ByteBuffer
import com.takahashirinta.ncrust.ui.player.WaveformStore

/**
 * Keep Media3's normal path from the decoder to AudioTrack. Observe only decoded
 * PCM, on the playback thread, without inserting a copying processor into the pipeline.
 */
@UnstableApi
class VisualizerRenderersFactory(
    context: Context,
    private val onAudioTrack: (android.media.AudioTrack) -> Unit = {},
) : DefaultRenderersFactory(context) {

    override fun buildAudioSink(
        context: Context,
        enableFloatOutput: Boolean,
        enableAudioTrackPlaybackParams: Boolean,
    ): AudioSink {
        // TransparentWaveformSink handles multichannel PCM without a downmix matrix.
        val waveformSink = TransparentWaveformSink(isVisible = { WaveformStore.analyzeWhileVisible })
        val defaultProvider = DefaultAudioSink.AudioTrackProvider.DEFAULT
        val output = DefaultAudioSink.Builder(context)
            .setAudioTrackProvider(object : DefaultAudioSink.AudioTrackProvider by defaultProvider {
                override fun getAudioTrack(
                    config: AudioSink.AudioTrackConfig,
                    audioAttributes: androidx.media3.common.AudioAttributes,
                    audioSessionId: Int,
                    context: Context?,
                ): android.media.AudioTrack = defaultProvider
                    .getAudioTrack(config, audioAttributes, audioSessionId, context)
                    .also(onAudioTrack)
            })
            .setEnableFloatOutput(enableFloatOutput)
            .setEnableAudioTrackPlaybackParams(enableAudioTrackPlaybackParams)
            .build()
        return WaveformAudioSink(output, waveformSink)
    }
}

/**
 * TeeAudioProcessor copies every input into another direct buffer, even with
 * visualization hidden. A read-only, synchronous view is enough for observation.
 * Media3 retries the same buffer until the sink returns true. Do not retain it.
 */
@UnstableApi
internal class WaveformAudioSink(
    delegate: AudioSink,
    private val waveform: TransparentWaveformSink,
) : ForwardingAudioSink(delegate) {
    private var pcm: Format? = null
    private var retrying = false

    override fun configure(inputFormat: Format, specifiedBufferSize: Int, outputChannels: IntArray?) {
        super.configure(inputFormat, specifiedBufferSize, outputChannels)
        pcm = inputFormat.takeIf { it.sampleMimeType == MimeTypes.AUDIO_RAW }
        resetAnalysis()
    }

    override fun handleBuffer(buffer: ByteBuffer, presentationTimeUs: Long, encodedAccessUnitCount: Int): Boolean {
        if (pcm != null && !retrying && buffer.hasRemaining()) waveform.handleBuffer(buffer)
        val consumed = super.handleBuffer(buffer, presentationTimeUs, encodedAccessUnitCount)
        retrying = !consumed
        return consumed
    }

    override fun flush() {
        super.flush()
        resetAnalysis()
    }

    override fun reset() {
        super.reset()
        pcm = null
        retrying = false
    }

    private fun resetAnalysis() {
        retrying = false
        pcm?.let { waveform.flush(it.sampleRate, it.channelCount, it.pcmEncoding) }
    }
}
