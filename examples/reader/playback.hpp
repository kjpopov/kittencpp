#pragma once
#include "kitten.hpp"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <span>
#include <thread>

namespace reader {
// One UI thread owns the playback cursor. The worker only appends chunks.
class Playback {
    kitten::Engine& engine;
    std::string text;
    std::mutex mutex;
    std::condition_variable_any room;
    std::deque<kitten::Speech> chunks;
    std::size_t current = 0, offset = 0;
    bool finished = false;
    std::exception_ptr error;
    std::jthread worker; // Joins before destroying the queue or document.
    void generate(std::stop_token stop, std::size_t byte);

public:
    Playback(kitten::Engine& engine, std::string text);
    void stop();
    // Discard device audio before seeking. Returns true for a cache hit.
    bool seek(std::size_t byte);
    // Skip samples already queued at the device. Valid until advance or seek.
    std::span<const float> pending(std::size_t queued);
    void advance(std::size_t played);
    std::optional<kitten::Word> highlight();
    bool done();
};
} // namespace reader
