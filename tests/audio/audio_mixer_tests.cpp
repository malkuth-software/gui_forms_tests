// The GUIForms::Audio mixer (layer c), offline and on the null backend. Each
// check hunts a class:
//   - every voice control in every voice state answers as the header says
//     (fresh, playing, paused, stopped, ended, after shutdown), and every
//     value outside a control's domain is refused in every open state;
//   - controls settle at the block boundary: whatever was asked between two
//     blocks, the next block plays the last intent from its first frame;
//   - every class of seek target (start, middle, last frame, end, past the
//     end, past a multiple of a loop's length) lands where the header says;
//   - every pairing of clip rate and engine rate plays the clip for its
//     duration (converted once, not per block) and keeps its level;
//   - a generator is prepared at the engine's rate before its first render;
//   - a device engine runs at its device's rate and closes its voices.

#include "gui_forms/audio/audio.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

void require(const bool condition, const std::string& message) {
    if (!condition) { throw std::runtime_error(message); }
}

// A stereo ramp: frame i holds (i + 1) / 1024 on the left and its negative
// on the right, so a frame's value names its index.
std::shared_ptr<const gui_forms::AudioClip> ramp_clip(const std::size_t frames, const std::uint32_t rate = 48000) {
    std::vector<float> samples(frames * 2);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        samples[frame * 2] = static_cast<float>(frame + 1) / 1024.0f;
        samples[frame * 2 + 1] = -static_cast<float>(frame + 1) / 1024.0f;
    }
    gui_forms::AudioClipResult made = gui_forms::AudioClip::copy(samples, rate);
    require(made.status == gui_forms::AudioStatus::ok, "a ramp clip is made");
    return made.clip;
}

std::shared_ptr<const gui_forms::AudioClip> level_clip(const std::size_t frames, const std::uint32_t rate,
                                                       const float level) {
    std::vector<float> samples(frames * 2, level);
    gui_forms::AudioClipResult made = gui_forms::AudioClip::copy(samples, rate);
    require(made.status == gui_forms::AudioStatus::ok, "a level clip is made");
    return made.clip;
}

// The frame index a ramp sample names, or -1 for silence.
long frame_of(const float sample) {
    if (sample == 0.0f) { return -1; }
    const long index = std::lround(static_cast<double>(sample) * 1024.0) - 1;
    return index;
}

gui_forms::AudioEngineOptions offline_at(const std::uint32_t rate) {
    gui_forms::AudioEngineOptions options{};
    options.offline = true;
    options.rate = rate;
    return options;
}

enum class VoiceShape { fresh, playing, paused, stopped, ended };

const char* shape_name(const VoiceShape shape) {
    switch (shape) {
    case VoiceShape::fresh: return "fresh";
    case VoiceShape::playing: return "playing";
    case VoiceShape::paused: return "paused";
    case VoiceShape::stopped: return "stopped";
    case VoiceShape::ended: return "ended";
    }
    return "?";
}

// Brings a one-shot voice of an 8-frame ramp into `shape`.
void shape_voice(gui_forms::AudioEngine& engine, gui_forms::AudioVoice& voice, const VoiceShape shape) {
    std::array<float, 8> block{};
    if (shape == VoiceShape::fresh) { return; }
    require(voice.play() == gui_forms::AudioStatus::ok, "play to shape");
    if (shape == VoiceShape::ended) {
        std::array<float, 64> past{};
        require(engine.render(past) == gui_forms::AudioStatus::ok, "render to the end");
        require(!voice.playing(), "a one-shot voice that played out is not playing");
        return;
    }
    require(engine.render(block) == gui_forms::AudioStatus::ok, "render to shape");
    if (shape == VoiceShape::paused) { require(voice.pause() == gui_forms::AudioStatus::ok, "pause to shape"); }
    if (shape == VoiceShape::stopped) { require(voice.stop() == gui_forms::AudioStatus::ok, "stop to shape"); }
}

void controls_in_every_state() {
    using gui_forms::AudioStatus;
    const std::array<VoiceShape, 5> shapes{VoiceShape::fresh, VoiceShape::playing, VoiceShape::paused,
                                           VoiceShape::stopped, VoiceShape::ended};
    const std::array<double, 5> bad_gains{-0.1, 1.1, std::numeric_limits<double>::quiet_NaN(),
                                          std::numeric_limits<double>::infinity(), -0.0 - 1e-9};
    const std::array<double, 4> bad_rates{0.2, 4.1, std::numeric_limits<double>::quiet_NaN(),
                                          -std::numeric_limits<double>::infinity()};
    const std::shared_ptr<const gui_forms::AudioClip> clip = ramp_clip(16);
    for (const VoiceShape shape : shapes) {
        const std::string name = std::string("a ") + shape_name(shape) + " voice";
        gui_forms::AudioEngine engine{};
        require(engine.open(true) == AudioStatus::ok, name + ": engine");
        gui_forms::AudioVoice voice{};
        require(engine.voice(clip, false, voice, true) == AudioStatus::ok, name + ": admitted");
        shape_voice(engine, voice, shape);
        for (const double gain : bad_gains) {
            require(voice.set_gain(gain) == AudioStatus::invalid_value, name + ": refuses a gain outside [0,1]");
        }
        for (const double rate : bad_rates) {
            require(voice.set_rate(rate) == AudioStatus::invalid_value, name + ": refuses a rate outside [.25,4]");
        }
        require(voice.seek(std::chrono::nanoseconds(-1)) == AudioStatus::invalid_value, name + ": refuses a negative seek");
        require(voice.set_gain(0.5) == AudioStatus::ok, name + ": takes a gain");
        require(voice.set_rate(1.5) == AudioStatus::ok, name + ": takes a rate");
        require(voice.seek(std::chrono::nanoseconds(0)) == AudioStatus::ok, name + ": takes a seek");
        require(voice.pause() == AudioStatus::ok, name + ": pauses");
        require(voice.play() == AudioStatus::ok, name + ": plays");
        require(voice.stop() == AudioStatus::ok, name + ": stops");
        engine.shutdown();
        require(voice.play() == AudioStatus::closed && voice.pause() == AudioStatus::closed &&
                    voice.stop() == AudioStatus::closed && voice.set_gain(0.5) == AudioStatus::closed &&
                    voice.set_rate(1.0) == AudioStatus::closed &&
                    voice.seek(std::chrono::nanoseconds(0)) == AudioStatus::closed,
                name + ": every control is closed after shutdown");
        require(!voice.playing() && voice.position().count() == 0, name + ": a closed voice is still");
    }
    gui_forms::AudioEngine engine{};
    require(engine.open(true) == AudioStatus::ok, "engine for fixed-rate voices");
    gui_forms::AudioVoice fixed{};
    require(engine.voice(clip, false, fixed) == AudioStatus::ok, "fixed-rate voice");
    require(fixed.set_rate(1.0) == AudioStatus::ok, "a fixed-rate voice takes rate 1");
    require(fixed.set_rate(2.0) == AudioStatus::invalid_value, "a fixed-rate voice refuses another rate");
    gui_forms::AudioVoice empty{};
    require(empty.play() == AudioStatus::closed && empty.seek(std::chrono::nanoseconds(0)) == AudioStatus::closed,
            "a voice never admitted is closed");
}

void settle_at_block_boundary() {
    using gui_forms::AudioStatus;
    const std::shared_ptr<const gui_forms::AudioClip> level = level_clip(4096, 48000, 0.5f);
    gui_forms::AudioEngine engine{};
    require(engine.open(true) == AudioStatus::ok, "engine for the settle");
    gui_forms::AudioVoice voice{};
    require(engine.voice(level, true, voice) == AudioStatus::ok, "a looping level voice");
    std::array<float, 64> block{};
    // Several intents between two blocks: the last of each kind plays from
    // the next block's first frame, and nothing in between is heard.
    require(voice.set_gain(0.1) == AudioStatus::ok && voice.set_gain(1.0) == AudioStatus::ok &&
                voice.set_gain(0.5) == AudioStatus::ok, "three gains");
    require(voice.play() == AudioStatus::ok && voice.pause() == AudioStatus::ok && voice.play() == AudioStatus::ok,
            "play, pause, play");
    require(engine.render(block) == AudioStatus::ok, "render the settled block");
    for (const float sample : block) { require(sample == 0.25f, "the last gain plays from the block's first frame"); }
    require(voice.pause() == AudioStatus::ok && voice.play() == AudioStatus::ok && voice.pause() == AudioStatus::ok,
            "pause, play, pause");
    require(engine.render(block) == AudioStatus::ok, "render the paused block");
    for (const float sample : block) { require(sample == 0.0f, "the last intent, paused, holds the whole block"); }

    const std::shared_ptr<const gui_forms::AudioClip> ramp = ramp_clip(256);
    gui_forms::AudioVoice seeker{};
    require(engine.voice(ramp, false, seeker) == AudioStatus::ok, "a ramp voice");
    require(voice.stop() == AudioStatus::ok, "the level voice stops");
    // Half a frame into frames 10 and 100 at 48 kHz.
    const std::chrono::nanoseconds tenth{1000000000LL * 21 / 96000};
    const std::chrono::nanoseconds hundredth{1000000000LL * 201 / 96000};
    require(seeker.seek(tenth) == AudioStatus::ok && seeker.seek(hundredth) == AudioStatus::ok, "two seeks");
    require(seeker.play() == AudioStatus::ok, "the ramp plays");
    std::array<float, 8> head{};
    require(engine.render(head) == AudioStatus::ok, "render after two seeks");
    require(frame_of(head[0]) == 100, "the last seek wins, from the block's first frame");
}

void seek_targets() {
    using gui_forms::AudioStatus;
    constexpr std::size_t length = 480; // 10 ms at 48 kHz
    const std::chrono::nanoseconds frame_time{1000000000LL / 48000};
    struct Target final {
        const char* name;
        std::uint64_t frame;
    };
    const std::array<Target, 6> targets{{{"start", 0},
                                         {"middle", length / 2},
                                         {"last frame", length - 1},
                                         {"end", length},
                                         {"past the end", length + 7},
                                         {"past a multiple of the length", 3 * length + 5}}};
    const std::shared_ptr<const gui_forms::AudioClip> clip = ramp_clip(length);
    for (const bool loop : {false, true}) {
        for (const Target& target : targets) {
            const std::string name = std::string(loop ? "a loop" : "a one-shot") + " seek to " + target.name;
            gui_forms::AudioEngine engine{};
            require(engine.open(true) == AudioStatus::ok, name + ": engine");
            gui_forms::AudioVoice voice{};
            require(engine.voice(clip, loop, voice) == AudioStatus::ok, name + ": voice");
            // A position half a frame into the target lands on the target.
            const std::chrono::nanoseconds position =
                frame_time * static_cast<std::int64_t>(target.frame) + frame_time / 2;
            require(voice.seek(position) == AudioStatus::ok, name + ": taken");
            require(voice.play() == AudioStatus::ok, name + ": plays");
            std::array<float, 4> block{};
            require(engine.render(block) == AudioStatus::ok, name + ": renders");
            if (loop) {
                require(frame_of(block[0]) == static_cast<long>(target.frame % length),
                        name + ": a loop lands modulo its length");
                require(voice.playing(), name + ": a loop keeps playing");
            } else if (target.frame >= length) {
                require(block[0] == 0.0f && block[2] == 0.0f, name + ": a one-shot past its end is silent");
                require(!voice.playing(), name + ": and has ended");
            } else {
                require(frame_of(block[0]) == static_cast<long>(target.frame), name + ": lands on its frame");
                require(block[1] == -block[0], name + ": both channels from the same frame");
            }
        }
    }
}

void rate_pairings() {
    using gui_forms::AudioStatus;
    const std::array<std::uint32_t, 4> rates{44100, 48000, 96000, 192000};
    for (const std::uint32_t clip_rate : rates) {
        for (const std::uint32_t engine_rate : rates) {
            const std::string name = "a " + std::to_string(clip_rate) + " Hz clip in a " +
                                     std::to_string(engine_rate) + " Hz engine";
            // A tenth of a second at 0.5.
            const std::size_t clip_frames = clip_rate / 10;
            const std::shared_ptr<const gui_forms::AudioClip> clip = level_clip(clip_frames, clip_rate, 0.5f);
            gui_forms::AudioEngine engine{};
            require(engine.open(offline_at(engine_rate)) == AudioStatus::ok, name + ": engine");
            require(engine.rate() == engine_rate, name + ": the engine runs at its rate");
            require(engine.prepare(clip) == AudioStatus::ok, name + ": prepared");
            gui_forms::AudioVoice voice{};
            require(engine.voice(clip, false, voice) == AudioStatus::ok, name + ": voice");
            require(voice.play() == AudioStatus::ok, name + ": plays");
            const std::size_t expected = engine_rate / 10;
            const std::size_t blocks = ((expected + 4096) * 2 + 2047) / 2048;
            std::vector<float> mix(blocks * 2048, 0.0f);
            for (std::size_t offset = 0; offset < mix.size(); offset += 2048) {
                const std::span<float> block(mix.data() + offset, 2048);
                require(engine.render(block) == AudioStatus::ok, name + ": renders");
            }
            std::size_t sounding = 0;
            for (std::size_t index = 0; index < mix.size(); index += 2) {
                if (std::abs(mix[index]) > 1e-4f) { sounding = index / 2 + 1; }
            }
            const long difference = static_cast<long>(sounding) - static_cast<long>(expected);
            require(difference >= -2 && difference <= 2, name + ": plays for the clip's duration");
            const float middle = mix[expected];
            require(std::abs(middle - 0.5f) < 1e-3f, name + ": keeps the clip's level");
            require(!voice.playing(), name + ": ends");
            const std::int64_t heard = voice.position().count();
            require(std::abs(heard - 100000000LL) < 100000LL, name + ": its position ends at its duration");
        }
    }
    gui_forms::AudioEngine refused{};
    require(refused.open(offline_at(gui_forms::audio_minimum_rate - 1)) == AudioStatus::invalid_value,
            "an engine rate below the minimum is refused");
    require(refused.open(offline_at(gui_forms::audio_maximum_rate + 1)) == AudioStatus::invalid_value,
            "an engine rate above the maximum is refused");
    const std::array<float, 2> frame{0.1f, 0.1f};
    require(gui_forms::AudioClip::copy(frame, gui_forms::audio_minimum_rate - 1).status ==
                AudioStatus::invalid_format, "a clip rate below the minimum is refused");
    require(gui_forms::AudioClip::copy(frame, gui_forms::audio_maximum_rate + 1).status ==
                AudioStatus::invalid_format, "a clip rate above the maximum is refused");
}

class RateGenerator final : public gui_forms::AudioGenerator {
public:
    std::uint32_t prepared{0};
    std::uint32_t rate_at_first_render{0};
    std::uint64_t renders{0};
    void prepare(const std::uint32_t rate) noexcept override { prepared = rate; }
    void render(std::span<float> stereo) noexcept override {
        if (renders == 0) { rate_at_first_render = prepared; }
        ++renders;
        for (float& sample : stereo) { sample = 0.125f; }
    }
};

void generators_prepared() {
    using gui_forms::AudioStatus;
    for (const std::uint32_t rate : {44100U, 48000U, 96000U}) {
        const std::string name = "a generator in a " + std::to_string(rate) + " Hz engine";
        gui_forms::AudioEngine engine{};
        require(engine.open(offline_at(rate)) == AudioStatus::ok, name + ": engine");
        const std::shared_ptr<RateGenerator> source = std::make_shared<RateGenerator>();
        gui_forms::AudioVoice voice{};
        require(engine.generator(source, voice) == AudioStatus::ok, name + ": admitted");
        require(voice.seek(std::chrono::nanoseconds(0)) == AudioStatus::invalid_value, name + ": refuses a seek");
        require(voice.play() == AudioStatus::ok, name + ": plays");
        std::array<float, 16> block{};
        require(engine.render(block) == AudioStatus::ok, name + ": renders");
        require((*source).rate_at_first_render == rate, name + ": prepared at the engine's rate first");
        require(block[0] == 0.125f, name + ": its frames are mixed");
    }
}

void device_engine() {
    using gui_forms::AudioStatus;
    gui_forms::AudioEngineOptions options{};
    options.backend = gui_forms::AudioBackend::null;
    gui_forms::AudioEngine engine{};
    require(engine.open(options) == AudioStatus::ok, "a device engine opens on the null backend");
    require(engine.rate() != 0 && engine.rate() == engine.facts().output_rate,
            "a device engine runs at its device's rate");
    std::array<float, 4> block{};
    require(engine.render(block) == AudioStatus::invalid_value, "a device engine does not render offline");
    const std::shared_ptr<const gui_forms::AudioClip> clip = level_clip(4800, 44100, 0.25f);
    gui_forms::AudioVoice voice{};
    require(engine.voice(clip, true, voice) == AudioStatus::ok, "a voice of a clip at another rate");
    // The device's blocks run from open, whatever the mixer does, so the
    // checks wait on the events they assert, counted from the play: the
    // mixer adopting the play (the voice's position moves) and the device
    // taking blocks after it. The limit only bounds a failure.
    const std::uint64_t blocks_at_play = engine.counters().blocks;
    require(voice.play() == AudioStatus::ok, "it plays on the device");
    const std::chrono::steady_clock::time_point limit = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((voice.position().count() == 0 || engine.counters().blocks < blocks_at_play + 8) &&
           std::chrono::steady_clock::now() < limit) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    require(voice.position().count() > 0, "the voice's position moves on the device");
    require(engine.counters().blocks >= blocks_at_play + 8, "the mixer feeds the device after the play");
    require(engine.poll() == AudioStatus::ok, "poll has nothing to adopt");
    engine.shutdown();
    require(engine.status() == AudioStatus::closed && engine.rate() == 0, "shutdown closes the engine");
    require(voice.play() == AudioStatus::closed, "shutdown closes the voices");
}

} // namespace

int main() {
    try {
        controls_in_every_state();
        settle_at_block_boundary();
        seek_targets();
        rate_pairings();
        generators_prepared();
        device_engine();
        std::cout << "Mixer controls, settle, seeks, rate pairings, generators and the device engine pass.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
