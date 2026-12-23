#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace kitten {
inline constexpr unsigned sample_rate = 24000;
inline constexpr std::size_t max_input_bytes = std::size_t{1024} * 1024;

struct Word {
    std::string text;
    std::size_t begin_byte, end_byte;     // Source text, half-open
    std::size_t begin_sample, end_sample; // Returned audio, half-open
};

struct Speech {
    std::vector<float> samples;
    std::vector<Word> words;
};

// Adaptive uses the interactive budget once, then switches to narration.
enum class ReadingProfile : std::uint8_t { adaptive, interactive, narration };

class Engine {
public:
    explicit Engine(const std::filesystem::path& model_dir);
    ~Engine();
    Speech speak(std::string_view text, std::string_view voice = "eleanor", float speed = 1.f,
                 ReadingProfile profile = ReadingProfile::adaptive);
    // Each chunk has document-relative byte offsets and chunk-relative sample offsets.
    void stream(std::string_view text, std::string_view voice, float speed, const std::function<void(Speech&&)>& emit,
                ReadingProfile profile = ReadingProfile::adaptive);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace kitten
