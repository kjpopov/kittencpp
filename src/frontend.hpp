#pragma once
#include "kitten.hpp"
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

struct json_object;
namespace kitten {
struct Tokens {
    std::vector<int64_t> ids{0};
    struct Span {
        size_t first, last, begin_byte, end_byte;
    };
    std::vector<Span> spans;
};

inline void check_stop(const std::stop_token& stop) {
    if (stop.stop_requested()) throw Cancelled{};
}

void encode(std::string_view text, json_object* lexicon, json_object* vocab, const std::function<void(Tokens&)>& emit,
            ReadingProfile profile = ReadingProfile::adaptive, const std::stop_token& stop = {},
            ResumeFrom resume = {});
} // namespace kitten
