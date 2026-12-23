#include "kitten.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <tuple>

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

int main(int argc, char** argv) try {
    require(argc == 2, "Pass model directory");
    kitten::Engine engine(argv[1]);
    const std::string text = "  Hello,  world!";
    for (auto voice :
         {"eleanor", "martha", "serena", "iris", "grace", "edith", "diana", "otis", "vincent", "max", "danny"}) {
        auto result = engine.speak(text, voice);
        float peak = 0;
        for (float sample : result.samples) {
            require(std::isfinite(sample) && std::abs(sample) <= 1, "Invalid sample");
            peak = std::max(peak, std::abs(sample));
        }
        require(peak > .01f, "Silent waveform");
        require(result.words.size() == 2, "Expected two words");
        size_t cursor = 0;
        for (const auto& word : result.words) {
            require(text.substr(word.begin_byte, word.end_byte - word.begin_byte) == word.text, "Text mismatch");
            require(cursor <= word.begin_sample && word.begin_sample < word.end_sample &&
                        word.end_sample <= result.samples.size(),
                    "Invalid word timing");
            cursor = word.end_sample;
        }
        require(result.words[0].text == "Hello" && result.words[1].text == "world", "Unexpected tokenization");
        std::cout << voice << ": " << result.samples.size() << " samples\n";
    }
    for (std::string bad : {"", "...", "✅", "```\nhello\n```"}) {
        try {
            engine.speak(bad);
        } catch (const std::runtime_error&) {
            continue;
        }
        throw std::runtime_error("Unexpectedly accepted: " + bad);
    }
    std::string article =
        "# Englishonly — ca**fé** ✅\n\n[Hel**lo**](https://example.org) **world** `abcxyzzy` 65%\n\n"
        "```cpp\nignored\n```\n\nIt’s nice. &#65; caf&eacute; &amp; 6&#53;&period;5&percnt; `& hello;`\n";
    std::vector<std::string> expected{"Englishonly", "ca**fé",      "Hel**lo", "world",
                                      "abcxyzzy",    "65%",         "It’s",    "nice",
                                      "&#65;",       "caf&eacute;", "&amp;",   "6&#53;&period;5&percnt;",
                                      "&",           "hello"};
    const auto document = article + article + article;
    auto spoken = engine.speak(document);
    require(spoken.words.size() == 3 * expected.size(), "Unexpected Markdown word count");
    size_t last_byte = 0, last_sample = 0;
    for (size_t i = 0; i < spoken.words.size(); ++i) {
        auto& w = spoken.words[i];
        require(w.text == expected[i % expected.size()] && w.begin_byte >= last_byte &&
                    document.substr(w.begin_byte, w.end_byte - w.begin_byte) == w.text,
                "Markdown byte offset mismatch");
        require(last_sample <= w.begin_sample && w.begin_sample < w.end_sample && w.end_sample <= spoken.samples.size(),
                "Invalid document timing across chunks");
        last_byte = w.end_byte;
        last_sample = w.end_sample;
    }
    std::string long_text(kitten::max_input_bytes + 1, 'x');
    for (const auto& [input, voice, speed] :
         {std::tuple{long_text, "eleanor", 1.f}, std::tuple{std::string("Hello"), "missing", 1.f},
          std::tuple{std::string("Hello"), "eleanor", 0.f}}) {
        try {
            engine.speak(input, voice, speed);
        } catch (const std::runtime_error&) {
            continue;
        }
        throw std::runtime_error("Expected input error");
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
