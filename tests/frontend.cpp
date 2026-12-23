#include "frontend.hpp"
#include <filesystem>
#include <iostream>
#include <json-c/json.h>
#include <memory>
#include <stdexcept>

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    auto load = [&](const char* name) {
        std::unique_ptr<json_object, decltype(&json_object_put)> obj(
            json_object_from_file((std::filesystem::path(argv[1]) / name).c_str()), json_object_put);
        if (!obj) throw std::runtime_error("Missing dictionary");
        return obj;
    };
    auto lexicon = load("g2p/cmu_misaki_us.json"), vocab = load("vocab.json");
    auto tokens = [&](std::string_view text) {
        std::vector<int64_t> ids;
        kitten::encode(text, lexicon.get(), vocab.get(),
                       [&](const kitten::Tokens& chunk) { ids.insert(ids.end(), chunk.ids.begin(), chunk.ids.end()); });
        return ids;
    };
    if (tokens("englishonly") != tokens("English only") || tokens("65%") != tokens("sixty five percent") ||
        tokens("1.5×") != tokens("one point five times"))
        throw std::runtime_error("Normalization mismatch");
    for (auto formatted : {"hel**lo**", "**hel**lo", "h*ell*o", "he***ll***o", "[hel**lo**](url)"}) {
        if (tokens(formatted) != tokens("hello"))
            throw std::runtime_error(std::string("Emphasis split a word: ") + formatted);
    }
    if (tokens("**Can**’t stop at ca**fé**.") != tokens("Can't stop at cafe.") ||
        tokens("**Hello** *world*!") != tokens("Hello world!") || tokens("one\ntwo") != tokens("one two") ||
        tokens("one**.**two") != tokens("one.two") || tokens("one\\*two") != tokens("one two") ||
        tokens("one`two`") != tokens("one two") || tokens("one[two](url)") != tokens("one two") ||
        tokens("one_two") != tokens("one two") || tokens("one**https://example.org** two") != tokens("one two"))
        throw std::runtime_error("Unexpected Markdown word boundary");
    std::string text;
    for (int i = 0; i < 100; ++i) text += "# Hello!\n\n- **World** [link](https://example.org) ✅\n\n";
    text += "| Test | Results |\n|---|---|\n| `foo` | 3.10 |\n\n";
    for (int i = 0; i < 400; ++i) text += "word ";
    text += std::string(128, 'w');
    size_t cursor = 0, words = 0, chunks = 0;
    kitten::encode(text, lexicon.get(), vocab.get(), [&](const kitten::Tokens& chunk) {
        if (chunk.ids.size() > 512 || chunk.spans.empty()) throw std::runtime_error("Invalid chunk");
        ++chunks;
        for (auto span : chunk.spans) {
            if (span.begin_byte < cursor || span.end_byte > text.size() || span.begin_byte >= span.end_byte ||
                span.first >= span.last || span.last > chunk.ids.size() - 2)
                throw std::runtime_error("Invalid source range");
            cursor = span.end_byte;
            ++words;
        }
    });
    if (words != 708 || chunks < 2 || cursor != text.size()) throw std::runtime_error("Missing words in long Markdown");
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
