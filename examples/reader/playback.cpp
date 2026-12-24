#include "playback.hpp"
#include <algorithm>
#include <stdexcept>

namespace reader {
Playback::Playback(kitten::Engine& engine, std::string text) : engine(engine), text(std::move(text)) {}

void Playback::generate(std::stop_token stop, std::size_t byte) {
    try {
        engine.stream(text, "eleanor", 1.f,
                      [&](kitten::Speech&& chunk) {
                          std::unique_lock lock(mutex);
                          // Buffer the current chunk plus two more. Stop wakes a blocked producer.
                          if (room.wait(lock, stop, [&] { return chunks.size() - current < 3; }))
                              chunks.push_back(std::move(chunk));
                      },
                      kitten::ReadingProfile::interactive, stop, {byte});
        std::lock_guard lock(mutex);
        finished = true;
    } catch (const kitten::Cancelled&) {
        // A later cache hit can resume after the last complete chunk.
        return;
    } catch (...) {
        std::lock_guard lock(mutex);
        error = std::current_exception();
    }
}

void Playback::stop() { worker = std::jthread{}; }

bool Playback::seek(std::size_t byte) {
    if (byte > text.size()) throw std::out_of_range("Seek outside document");
    bool cached = false;
    {
        std::lock_guard lock(mutex);
        for (std::size_t i = 0; i < chunks.size(); ++i) {
            const auto& words = chunks[i].words;
            auto word = std::ranges::find_if(
                words, [byte](const auto& w) { return w.begin_byte <= byte && byte < w.end_byte; });
            if (word == words.end()) continue;
            current = i;
            // Keep the first syllable even if the model starts inside its padding token.
            offset = word == words.begin() ? 0 : word->begin_sample;
            room.notify_one();
            if (!error && (finished || worker.joinable())) return true;
            cached = true;
            byte = chunks.back().words.back().end_byte;
            break;
        }
    }
    // Join outside the lock: a final callback may still be publishing audio.
    stop();
    if (!cached) {
        chunks.clear();
        current = offset = 0;
    }
    finished = false;
    error = nullptr;
    worker = std::jthread([this, byte](std::stop_token stop) { generate(std::move(stop), byte); });
    return cached;
}

std::span<const float> Playback::pending(std::size_t queued) {
    std::lock_guard lock(mutex);
    if (error) std::rethrow_exception(error);
    queued += offset;
    for (auto i = current; i < chunks.size(); ++i) {
        auto samples = std::span(chunks[i].samples);
        if (queued < samples.size()) return samples.subspan(queued);
        queued -= samples.size();
    }
    return {};
}

void Playback::advance(std::size_t played) {
    std::lock_guard lock(mutex);
    offset += played;
    while (current < chunks.size() && offset >= chunks[current].samples.size()) {
        offset -= chunks[current++].samples.size();
        if (current > 3) {
            chunks.pop_front();
            --current;
        }
        room.notify_one();
    }
}

std::optional<kitten::Word> Playback::highlight() {
    std::lock_guard lock(mutex);
    if (current < chunks.size()) {
        for (const auto& word : chunks[current].words)
            if (word.begin_sample <= offset && offset < word.end_sample) return word;
    }
    return {};
}

bool Playback::done() {
    std::lock_guard lock(mutex);
    return finished && current == chunks.size();
}
} // namespace reader
