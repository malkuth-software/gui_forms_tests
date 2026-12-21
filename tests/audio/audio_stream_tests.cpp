// GUIForms::Audio layers (a) and (b) on the null backend, which paces a
// stream on the clock with no device on every host. Each check hunts a class:
//   - every configuration field outside its limit is refused by both stream
//     kinds, leaves the stream closed and never calls the handler;
//   - every operation on a stream that is not open (never opened, closed,
//     moved from) answers closed, for both kinds;
//   - for every channel shape and block size, each block's spans are whole
//     frames of the configured channels, the output arrives zeroed, a fixed
//     block is exact and positions count every frame handed out;
//   - every answer (carry on, drain, abort) and every stop path leaves no
//     handler call running after it returns;
//   - a blocking stream refuses spans that are not whole frames and moves
//     exactly the frames it reports, both ways.

#include "gui_forms/audio/audio.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

void require(const bool condition, const std::string& message) {
    if (!condition) { throw std::runtime_error(message); }
}

gui_forms::AudioStreamConfig null_config(const std::uint32_t output_channels, const std::uint32_t input_channels) {
    gui_forms::AudioStreamConfig config{};
    config.backend = gui_forms::AudioBackend::null;
    config.output_channels = output_channels;
    config.input_channels = input_channels;
    return config;
}

// Waits on the clock for `done`, up to five seconds.
template <typename Done>
bool wait_for(const Done& done) {
    const std::chrono::steady_clock::time_point limit = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!done()) {
        if (std::chrono::steady_clock::now() > limit) { return false; }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

// Records what each block looked like, and answers as told.
class Recorder final : public gui_forms::AudioStreamHandler {
public:
    std::uint32_t output_channels{0};
    std::uint32_t input_channels{0};
    std::uint32_t fixed_frames{0};
    std::atomic<std::uint32_t> answer_after{0};
    gui_forms::AudioBlockAnswer answer{gui_forms::AudioBlockAnswer::carry_on};
    std::atomic<std::uint64_t> blocks{0};
    std::atomic<std::uint64_t> bad{0};
    std::atomic<bool> inside{false};
    std::uint64_t expected_position{0};
    std::atomic<std::uint64_t> notices{0};

    gui_forms::AudioBlockAnswer process(const gui_forms::AudioBlock& block, std::span<const float> input,
                                        std::span<float> output) noexcept override {
        inside.store(true);
        bool wrong = block.frames == 0 || block.frames > gui_forms::audio_maximum_block_frames;
        wrong = wrong || output.size() != static_cast<std::size_t>(block.frames) * output_channels;
        wrong = wrong || input.size() != static_cast<std::size_t>(block.frames) * input_channels;
        wrong = wrong || (fixed_frames != 0 && block.frames != fixed_frames);
        wrong = wrong || block.position != expected_position;
        for (float& sample : output) {
            wrong = wrong || sample != 0.0f;
            sample = 0.5f;
        }
        expected_position += block.frames;
        if (wrong) { bad.fetch_add(1); }
        const std::uint64_t count = blocks.fetch_add(1) + 1;
        gui_forms::AudioBlockAnswer given = gui_forms::AudioBlockAnswer::carry_on;
        if (answer_after.load() != 0 && count >= answer_after.load()) { given = answer; }
        inside.store(false);
        return given;
    }

    void changed(const gui_forms::AudioStreamNotice&) noexcept override { notices.fetch_add(1); }
};

// wait_for's conditions. The recorder has called process at least `count`
// times.
struct BlocksAtLeast final {
    const Recorder& recorder;
    std::uint64_t count;

    bool operator()() const { return recorder.blocks.load() >= count; }
};

// The stream has stopped (an answer ended it).
struct StreamStopped final {
    const gui_forms::AudioStream& stream;

    bool operator()() const { return stream.state() == gui_forms::AudioStreamState::stopped; }
};

void configuration_refusals() {
    using gui_forms::AudioStatus;
    std::vector<gui_forms::AudioStreamConfig> cases{};
    gui_forms::AudioStreamConfig config = null_config(2, 0);
    config.rate = gui_forms::audio_minimum_rate - 1;
    cases.push_back(config);
    config = null_config(2, 0);
    config.rate = gui_forms::audio_maximum_rate + 1;
    cases.push_back(config);
    config = null_config(gui_forms::audio_maximum_channels + 1, 0);
    cases.push_back(config);
    config = null_config(2, gui_forms::audio_maximum_channels + 1);
    cases.push_back(config);
    config = null_config(0, 0);
    cases.push_back(config);
    config = null_config(2, 0);
    config.block_frames = gui_forms::audio_maximum_block_frames + 1;
    cases.push_back(config);
    config = null_config(2, 0);
    config.buffering = gui_forms::audio_minimum_buffering - std::chrono::milliseconds(1);
    cases.push_back(config);
    config = null_config(2, 0);
    config.buffering = gui_forms::audio_maximum_buffering + std::chrono::milliseconds(1);
    cases.push_back(config);
    config = null_config(2, 0);
    config.buffering = std::chrono::nanoseconds(-1);
    cases.push_back(config);
    static const char not_utf8[] = {static_cast<char>(0xc3), static_cast<char>(0x28), 0};
    config = null_config(2, 0);
    config.output_device = std::string_view(not_utf8, 2);
    cases.push_back(config);
    config = null_config(2, 0);
    config.application_name = std::string_view(not_utf8, 2);
    cases.push_back(config);
    config = null_config(2, 0);
    config.backend = static_cast<gui_forms::AudioBackend>(200);
    cases.push_back(config);
    for (std::size_t index = 0; index < cases.size(); ++index) {
        const std::string name = "configuration case " + std::to_string(index);
        Recorder recorder{};
        gui_forms::AudioStream stream{};
        const AudioStatus opened = stream.open(cases[index], recorder);
        require(opened != AudioStatus::ok, name + ": a callback stream refuses it");
        require(!stream.is_open() && stream.state() == gui_forms::AudioStreamState::closed,
                name + ": a refused callback stream stays closed");
        require(!stream.failure_message().empty(), name + ": a refusal says why");
        gui_forms::AudioBlockingStream blocking{};
        const AudioStatus opened_blocking = blocking.open(cases[index]);
        require(opened_blocking == opened, name + ": both kinds refuse it alike");
        require(!blocking.is_open(), name + ": a refused blocking stream stays closed");
        require(recorder.blocks.load() == 0, name + ": a refused open calls no handler");
    }
}

// Every operation of a stream that is not open answers closed.
void require_closed(gui_forms::AudioStream& stream, const std::string& name) {
    using gui_forms::AudioStatus;
    require(!stream.is_open(), name + ": not open");
    require(stream.state() == gui_forms::AudioStreamState::closed, name + ": state closed");
    require(stream.start() == AudioStatus::closed, name + ": start closed");
    require(stream.stop() == AudioStatus::closed, name + ": stop closed");
    require(stream.abort() == AudioStatus::closed, name + ": abort closed");
    require(stream.facts().output_rate == 0 && stream.counters().blocks == 0, name + ": no facts or counters");
    stream.close();
}

void require_closed(gui_forms::AudioBlockingStream& stream, const std::string& name) {
    using gui_forms::AudioStatus;
    std::array<float, 4> frames{};
    require(!stream.is_open(), name + ": not open");
    require(stream.state() == gui_forms::AudioStreamState::closed, name + ": state closed");
    require(stream.start() == AudioStatus::closed, name + ": start closed");
    require(stream.stop() == AudioStatus::closed, name + ": stop closed");
    require(stream.write(frames, std::chrono::nanoseconds(0)).status == AudioStatus::closed, name + ": write closed");
    require(stream.read(frames, std::chrono::nanoseconds(0)).status == AudioStatus::closed, name + ": read closed");
    require(stream.writable_frames() == 0 && stream.readable_frames() == 0, name + ": no frames");
    stream.close();
}

void closed_streams() {
    using gui_forms::AudioStatus;
    gui_forms::AudioStream never{};
    require_closed(never, "a callback stream never opened");
    Recorder recorder{};
    recorder.output_channels = 2;
    gui_forms::AudioStream closed{};
    require(closed.open(null_config(2, 0), recorder) == AudioStatus::ok, "open to close");
    closed.close();
    require_closed(closed, "a closed callback stream");
    gui_forms::AudioStream source{};
    require(source.open(null_config(2, 0), recorder) == AudioStatus::ok, "open to move");
    gui_forms::AudioStream target(std::move(source));
    require_closed(source, "a moved-from callback stream");
    require(target.is_open() && target.state() == gui_forms::AudioStreamState::stopped, "the move keeps the stream");
    target.close();

    gui_forms::AudioBlockingStream never_blocking{};
    require_closed(never_blocking, "a blocking stream never opened");
    gui_forms::AudioBlockingStream closed_blocking{};
    require(closed_blocking.open(null_config(2, 2)) == AudioStatus::ok, "open a blocking stream to close");
    closed_blocking.close();
    require_closed(closed_blocking, "a closed blocking stream");
    gui_forms::AudioBlockingStream moved_blocking{};
    require(moved_blocking.open(null_config(2, 2)) == AudioStatus::ok, "open a blocking stream to move");
    gui_forms::AudioBlockingStream kept_blocking{};
    kept_blocking = std::move(moved_blocking);
    require_closed(moved_blocking, "a moved-from blocking stream");
    require(kept_blocking.is_open(), "a move-assigned blocking stream is open");
}

void block_shapes() {
    using gui_forms::AudioStatus;
    struct Shape final {
        std::uint32_t output;
        std::uint32_t input;
    };
    const std::array<Shape, 6> shapes{{{1, 0}, {2, 0}, {0, 1}, {0, 2}, {1, 1}, {2, 2}}};
    const std::array<std::uint32_t, 3> block_sizes{0, 64, 480};
    for (const Shape& shape : shapes) {
        for (const std::uint32_t block_frames : block_sizes) {
            const std::string name = "shape " + std::to_string(shape.output) + " out, " + std::to_string(shape.input) +
                                     " in, block " + std::to_string(block_frames);
            Recorder recorder{};
            recorder.output_channels = shape.output;
            recorder.input_channels = shape.input;
            recorder.fixed_frames = block_frames;
            gui_forms::AudioStreamConfig config = null_config(shape.output, shape.input);
            config.block_frames = block_frames;
            gui_forms::AudioStream stream{};
            require(stream.open(config, recorder) == AudioStatus::ok, name + ": opens");
            require(stream.state() == gui_forms::AudioStreamState::stopped, name + ": opens stopped");
            require(stream.facts().backend == gui_forms::AudioBackend::null, name + ": on the null backend");
            require(stream.start() == AudioStatus::ok, name + ": starts");
            require(stream.state() == gui_forms::AudioStreamState::running, name + ": runs");
            require(wait_for(BlocksAtLeast{recorder, 6}), name + ": calls process");
            require(stream.stop() == AudioStatus::ok, name + ": stops");
            require(!recorder.inside.load(), name + ": no call runs after stop returns");
            const std::uint64_t after_stop = recorder.blocks.load();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            require(recorder.blocks.load() == after_stop, name + ": a stopped stream calls nothing");
            require(recorder.bad.load() == 0, name + ": every block is whole, shaped, zeroed and counted");
            const gui_forms::AudioStreamCounters counters = stream.counters();
            require(counters.blocks >= after_stop && counters.frames >= recorder.expected_position,
                    name + ": the counters count every block");
            require(stream.start() == AudioStatus::ok, name + ": starts again after stop");
            require(wait_for(BlocksAtLeast{recorder, after_stop + 1}), name + ": runs again");
            stream.close();
            require(!recorder.inside.load(), name + ": no call runs after close returns");
        }
    }
}

void answers() {
    using gui_forms::AudioStatus;
    const std::array<gui_forms::AudioBlockAnswer, 2> endings{gui_forms::AudioBlockAnswer::drain,
                                                             gui_forms::AudioBlockAnswer::abort};
    for (const gui_forms::AudioBlockAnswer ending : endings) {
        const std::string name = ending == gui_forms::AudioBlockAnswer::drain ? "drain" : "abort";
        Recorder recorder{};
        recorder.output_channels = 2;
        recorder.answer = ending;
        recorder.answer_after.store(3);
        gui_forms::AudioStream stream{};
        require(stream.open(null_config(2, 0), recorder) == AudioStatus::ok, name + ": opens");
        require(stream.start() == AudioStatus::ok, name + ": starts");
        require(wait_for(StreamStopped{stream}), name + ": the answer stops the stream");
        const std::uint64_t ended = recorder.blocks.load();
        require(ended >= 3, name + ": the stream ran until the answer");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        require(recorder.blocks.load() == ended, name + ": no block after the stream stopped");
        require(recorder.notices.load() > 0, name + ": the state change is noticed");
        recorder.answer_after.store(0);
        require(stream.start() == AudioStatus::ok, name + ": the stream starts again");
        require(wait_for(BlocksAtLeast{recorder, ended + 1}), name + ": and runs");
        require(stream.abort() == AudioStatus::ok, name + ": abort");
        require(!recorder.inside.load(), name + ": no call runs after abort returns");
    }
}

void blocking_transfers() {
    using gui_forms::AudioStatus;
    gui_forms::AudioBlockingStream stream{};
    require(stream.open(null_config(2, 1)) == AudioStatus::ok, "a duplex blocking stream opens");
    const std::size_t room = stream.writable_frames();
    require(room > 0, "a stopped blocking stream has room");
    std::vector<float> output(room * 2 + 2, 0.25f);
    const gui_forms::AudioTransfer odd = stream.write(std::span<const float>(output.data(), 3), std::chrono::nanoseconds(0));
    require(odd.status == AudioStatus::invalid_value && odd.frames == 0, "a write of part of a frame is refused");
    const gui_forms::AudioTransfer filled = stream.write(output, std::chrono::nanoseconds(0));
    require(filled.frames == room, "a write without waiting moves exactly the room there was");
    require(stream.writable_frames() == 0, "the ring is full");
    require(stream.start() == AudioStatus::ok, "the blocking stream starts");
    std::vector<float> block(480 * 2, 0.0f);
    for (int round = 0; round < 8; ++round) {
        const gui_forms::AudioTransfer sent = stream.write(block, std::chrono::seconds(2));
        require(sent.status == AudioStatus::ok && sent.frames == 480, "a waiting write moves every frame");
    }
    std::vector<float> input(480, 1.0f);
    for (int round = 0; round < 4; ++round) {
        const gui_forms::AudioTransfer got = stream.read(input, std::chrono::seconds(2));
        require(got.status == AudioStatus::ok && got.frames == 480, "a waiting read fills every frame");
    }
    for (const float sample : input) { require(sample == 0.0f, "null capture is silence"); }
    const gui_forms::AudioTransfer nothing = stream.write(std::span<const float>(), std::chrono::nanoseconds(0));
    require(nothing.status == AudioStatus::ok && nothing.frames == 0, "an empty write moves nothing");
    require(stream.stop() == AudioStatus::ok, "the blocking stream stops");
    stream.close();

    gui_forms::AudioBlockingStream capture{};
    require(capture.open(null_config(0, 2)) == AudioStatus::ok, "a capture-only blocking stream opens");
    std::array<float, 4> frames{};
    require(capture.write(frames, std::chrono::nanoseconds(0)).status == AudioStatus::invalid_value,
            "a capture-only stream refuses writes");
    gui_forms::AudioBlockingStream playback{};
    require(playback.open(null_config(2, 0)) == AudioStatus::ok, "a playback-only blocking stream opens");
    require(playback.read(frames, std::chrono::nanoseconds(0)).status == AudioStatus::invalid_value,
            "a playback-only stream refuses reads");
}

void devices() {
    require(gui_forms::audio_backend_built(gui_forms::AudioBackend::null), "the null backend is built everywhere");
    require(gui_forms::audio_backend_built(gui_forms::AudioBackend::automatic), "automatic is built everywhere");
    require(gui_forms::audio_backend_name(gui_forms::AudioBackend::null) == "null", "the null backend's name");
    require(gui_forms::audio_backend_name(static_cast<gui_forms::AudioBackend>(200)) == "unknown",
            "a value outside the set is unknown");
    const gui_forms::AudioDeviceList list = gui_forms::list_audio_devices(gui_forms::AudioBackend::null);
    require(list.status == gui_forms::AudioStatus::ok && !list.truncated, "the null backend lists its devices");
    bool playback = false;
    bool capture = false;
    for (const gui_forms::AudioDevice& device : list.devices) {
        require(!device.id.empty() && !device.name.empty(), "a device has an id and a name");
        require(device.channels >= 1 && device.channels <= gui_forms::audio_maximum_channels, "a device's channels");
        playback = playback || device.direction == gui_forms::AudioDirection::playback;
        capture = capture || device.direction == gui_forms::AudioDirection::capture;
        gui_forms::AudioStreamConfig config = null_config(
            device.direction == gui_forms::AudioDirection::playback ? 2 : 0,
            device.direction == gui_forms::AudioDirection::capture ? 2 : 0);
        if (device.direction == gui_forms::AudioDirection::playback) {
            config.output_device = device.id;
        } else {
            config.input_device = device.id;
        }
        gui_forms::AudioBlockingStream stream{};
        require(stream.open(config) == gui_forms::AudioStatus::ok, "a listed device's id opens");
    }
    require(playback && capture, "both directions are listed");
}

} // namespace

int main() {
    try {
        configuration_refusals();
        closed_streams();
        block_shapes();
        answers();
        blocking_transfers();
        devices();
        std::cout << "Audio stream refusals, closed states, block shapes, answers and blocking transfers pass.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
