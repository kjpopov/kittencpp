#pragma once

#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace kitten {
inline constexpr unsigned sample_rate = 24000;
inline constexpr std::size_t max_input_bytes = std::size_t{1024} * 1024;

// First match wins: application, user, then packs in the specified order.
struct Dictionaries {
    std::filesystem::path application;
    std::filesystem::path user;
    std::vector<std::filesystem::path> packs;
    // Empty path: use the bundled English fallback when present. nullopt: spell instead.
    std::optional<std::filesystem::path> g2p_model = std::filesystem::path{};
};

struct Word {
    std::string text;
    std::size_t begin_byte, end_byte;     // Source text, half-open
    std::size_t begin_sample, end_sample; // Returned audio, half-open
    // application, user, pack:N (one-based), builtin, context, compound, g2p, spelling or generated.
    std::string source = "builtin";
};

struct Speech {
    std::vector<float> samples;
    std::vector<Word> words;
};

// Adaptive uses the interactive budget once, then switches to narration.
enum class ReadingProfile : std::uint8_t { adaptive, interactive, narration };

// Bare HH:00 only. Midnight and noon are independent of this setting.
enum class HourStyle : std::uint8_t { hundreds, am_pm };

enum class ResumeBoundary : std::uint8_t { word, sentence, paragraph };

// Select the word containing this UTF-8 byte or the next spoken word.
// Larger boundaries rewind to the start of its sentence or Markdown block.
struct ResumeFrom {
    std::size_t byte = 0;
    ResumeBoundary boundary = ResumeBoundary::word;
};

class Cancelled final : public std::exception {
public:
    const char* what() const noexcept override { return "Speech synthesis cancelled"; }
};

class Engine {
public:
    // Read an optional versioned English pronunciation file once, before synthesis.
    explicit Engine(const std::filesystem::path& model_dir, const std::filesystem::path& dictionary = {},
                    HourStyle hour_style = HourStyle::hundreds);
    static Engine with_dictionaries(const std::filesystem::path& model_dir, const Dictionaries& dictionaries,
                                    HourStyle hour_style = HourStyle::hundreds);
    ~Engine();
    // Sorted voice IDs from the installed English pack. Valid for the engine lifetime.
    const std::vector<std::string>& voice_names() const noexcept;
    // Both calls throw Cancelled on observing a stop request. Wait for the call
    // to finish before reusing the engine or releasing callback state.
    Speech speak(std::string_view text, std::string_view voice = "eleanor", float speed = 1.f,
                 ReadingProfile profile = ReadingProfile::adaptive, std::stop_token stop = {}, ResumeFrom resume = {});
    // Each chunk has document-relative byte offsets and chunk-relative sample offsets.
    void stream(std::string_view text, std::string_view voice, float speed, const std::function<void(Speech&&)>& emit,
                ReadingProfile profile = ReadingProfile::adaptive, std::stop_token stop = {}, ResumeFrom resume = {});

private:
    struct Impl;
    explicit Engine(std::unique_ptr<Impl> implementation);
    std::unique_ptr<Impl> impl;
};
} // namespace kitten
