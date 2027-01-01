#pragma once
#include "kitten.hpp"
#include <cstdint>
#include <functional>
#include <map>
#include <string_view>
#include <vector>

namespace Ort {
struct Env;
}
struct json_object;
namespace kitten {
inline constexpr size_t max_word_size = 32;
using Grammar = std::function<std::string(std::string_view)>;
Grammar load_grammar(const std::filesystem::path& dir, HourStyle hour_style = HourStyle::hundreds);
using G2p = std::function<std::string(std::string_view, const std::stop_token&)>;
inline constexpr const char* default_g2p = "g2p/english.onnx";
G2p load_g2p(Ort::Env& env, const std::filesystem::path& dir, const std::optional<std::filesystem::path>& model);
struct Pronunciation {
    std::string phones;
    std::string source;
};
using Overrides = std::map<std::string, Pronunciation>;
Overrides load_overrides(const Dictionaries& dictionaries, json_object* lexicon, json_object* vocab);
int64_t token_id(json_object* vocab, std::string_view symbol);
std::vector<int64_t> phoneme_ids(json_object* vocab, std::string_view phones, bool validate_english = false);

struct Tokens {
    std::vector<int64_t> ids{0};
    struct Span {
        size_t first, last, begin_byte, end_byte;
        std::string source;
    };
    std::vector<Span> spans;
};

inline void check_stop(const std::stop_token& stop) {
    if (stop.stop_requested()) throw Cancelled{};
}

void encode(std::string_view text, json_object* lexicon, json_object* vocab, const Grammar& grammar,
            const std::function<void(Tokens&)>& emit, ReadingProfile profile = ReadingProfile::adaptive,
            const std::stop_token& stop = {}, ResumeFrom resume = {}, const Overrides& overrides = {},
            const G2p& g2p = {});
} // namespace kitten
