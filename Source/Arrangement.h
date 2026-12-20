#pragma once

#include <JuceHeader.h>
#include "BuiltinSynth.h"

// 多轨编曲：导入 MIDI 文件，按通道分轨，内置音色多通道播放，
// 每轨可调音量/声像/静音，带走带（播放/停止/循环/进度）与导出 WAV。
class Arrangement
{
public:
    struct TrackInfo
    {
        int channel = 0;
        int program = 0;
        bool isDrums = false;
        juce::String name;
        int noteCount = 0;
    };

    juce::String loadMidiFile (const juce::File& file);
    bool isLoaded() const { return loaded; }
    juce::String getFileName() const { return fileName; }
    double getDurationSeconds() const { return durationSeconds; }
    const std::vector<TrackInfo>& getTracks() const { return tracks; }

    void play() { playing.store (true); }
    void stop();
    bool isPlaying() const { return playing.load(); }
    void setLooping (bool shouldLoop) { looping.store (shouldLoop); }
    bool isLooping() const { return looping.load(); }
    double getPositionSeconds() const { return positionSeconds.load(); }
    void setPositionSeconds (double seconds);

    // 混音台（消息线程调用，音频线程读原子值）
    void setTrackVolume (int channel, float volume) { trackVolume[(size_t) channel].store (volume); }
    void setTrackPan (int channel, float pan) { trackPan[(size_t) channel].store (pan); }
    void setTrackMuted (int channel, bool muted) { trackMuted[(size_t) channel].store (muted); }
    float getTrackVolume (int channel) const { return trackVolume[(size_t) channel].load(); }
    float getTrackPan (int channel) const { return trackPan[(size_t) channel].load(); }
    bool isTrackMuted (int channel) const { return trackMuted[(size_t) channel].load(); }

    // 音频线程：把当前播放位置的编曲渲染进 buffer（已清零），过内置音色。
    // 调用方持引擎锁，保证与 loadMidiFile 不并发。
    void process (juce::AudioBuffer<float>& buffer, BuiltinSynth& synth, double sampleRate);

    // 离线导出整首编曲为 WAV（消息线程，阻塞数秒）。返回错误信息，空=成功。
    juce::String renderToWav (BuiltinSynth& synth, const juce::File& outputFile);

private:
    struct Event
    {
        double time;
        juce::MidiMessage message;
    };

    void applyMixerToSynth (BuiltinSynth& synth);
    void resetSynthChannels (BuiltinSynth& synth);

    std::vector<Event> events;
    std::vector<TrackInfo> tracks;
    juce::String fileName;
    double durationSeconds = 0.0;
    bool loaded = false;

    std::atomic<bool> playing { false };
    std::atomic<bool> looping { false };
    std::atomic<double> positionSeconds { 0.0 };
    size_t nextEventIndex = 0;
    bool channelsInitialised = false;

    std::array<std::atomic<float>, 16> trackVolume;
    std::array<std::atomic<float>, 16> trackPan;
    std::array<std::atomic<bool>, 16> trackMuted;

public:
    Arrangement()
    {
        for (int i = 0; i < 16; ++i)
        {
            trackVolume[(size_t) i].store (1.0f);
            trackPan[(size_t) i].store (0.0f);
            trackMuted[(size_t) i].store (false);
        }
    }
};
