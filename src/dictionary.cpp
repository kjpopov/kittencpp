#include "frontend.hpp"
#include <fstream>
#include <json-c/json.h>
#include <stdexcept>

namespace kitten {
using std::string_view;

int64_t token_id(json_object* vocab, string_view symbol) {
    auto* entry = json_object_object_get(vocab, std::string(symbol).c_str());
    if (!json_object_is_type(entry, json_type_int) || json_object_get_int(entry) < 1 ||
        json_object_get_int(entry) > 177)
        throw std::runtime_error("Invalid phoneme in model vocabulary");
    return json_object_get_int64(entry);
}

std::vector<int64_t> phoneme_ids(json_object* vocab, string_view phones, bool validate_english) {
    // The English lexicon uses a subset of Mini's multilingual vocabulary.
    constexpr string_view alphabet = "AIOTWYbdfhijklmnpstuvwzæðŋɑɔəɛɜɡɪɹʃʊʌʒʤʧˈˌθᵊᵻ ";
    std::vector<int64_t> ids;
    bool needs_phone = true, stressed = false;
    while (!phones.empty()) {
        size_t width = 1;
        while (width < phones.size() && (static_cast<unsigned char>(phones[width]) & 0xc0U) == 0x80) ++width;
        const auto symbol = phones.substr(0, width);
        phones.remove_prefix(width);
        if (validate_english) {
            const bool space = symbol == " ";
            const bool stress = symbol == "ˈ" || symbol == "ˌ";
            if (alphabet.find(symbol) == alphabet.npos || (space && needs_phone) || (stress && stressed))
                throw std::runtime_error("Invalid English phoneme, spacing or stress mark");
            needs_phone = space || stress;
            stressed = stress;
        }
        ids.push_back(token_id(vocab, symbol));
        if (ids.size() > 508) throw std::runtime_error("Pronunciation exceeds 508 tokens");
    }
    if (ids.empty() || (validate_english && needs_phone)) throw std::runtime_error("Incomplete pronunciation");
    return ids;
}

namespace {
std::string key(string_view value) {
    if (value.empty() || value.size() > max_word_size || value.front() == '\'' || value.back() == '\'' ||
        value.find("''") != value.npos)
        throw std::runtime_error("Expected one English word of up to 32 characters");
    std::string result(value);
    for (auto& c : result) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        if ((c < 'a' || c > 'z') && c != '\'') throw std::runtime_error("Expected English letters or apostrophes");
    }
    return result;
}

std::string respell(json_object* lexicon, string_view words) {
    std::string result;
    for (;;) {
        const auto space = words.find(' ');
        auto* entry = json_object_object_get(lexicon, key(words.substr(0, space)).c_str());
        if (!json_object_is_type(entry, json_type_string)) throw std::runtime_error("Unknown word in respelling");
        if (!result.empty()) result += ' ';
        result += json_object_get_string(entry);
        if (space == words.npos) return result;
        words.remove_prefix(space + 1);
    }
}

void parse_entry(string_view line, const std::string& source, Overrides& entries, json_object* lexicon,
                 json_object* vocab) {
    auto word = key(line.substr(0, line.find(' ')));
    line.remove_prefix(word.size());
    std::string phones;
    if (line.starts_with(" say "))
        phones = respell(lexicon, line.substr(5));
    else if (line.starts_with(" phones "))
        phones = line.substr(8);
    else
        throw std::runtime_error("Expected 'WORD say WORDS' or 'WORD phones PHONEMES'");
    phoneme_ids(vocab, phones, true);
    if (!entries.emplace(std::move(word), Pronunciation{std::move(phones), source}).second)
        throw std::runtime_error("Duplicate word");
}

Overrides load_file(const std::filesystem::path& path, const std::string& source, json_object* lexicon,
                    json_object* vocab) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Cannot open pronunciation dictionary");
    std::string data(max_input_bytes + 1, '\0');
    file.read(data.data(), static_cast<std::streamsize>(data.size()));
    if (file.bad() || (file.fail() && !file.eof())) throw std::runtime_error("Cannot read pronunciation dictionary");
    data.resize(file.gcount());
    if (data.size() > max_input_bytes) throw std::runtime_error("Pronunciation dictionary exceeds 1 MiB");
    Overrides entries;
    string_view remaining(data);
    for (size_t number = 1;; ++number) {
        const auto newline = remaining.find('\n');
        auto line = remaining.substr(0, newline);
        if (line.ends_with('\r')) line.remove_suffix(1);
        try {
            if (number == 1) {
                if (line != "kitten-dictionary 1") throw std::runtime_error("Expected 'kitten-dictionary 1'");
            } else if (!line.empty()) {
                parse_entry(line, source, entries, lexicon, vocab);
            }
        } catch (const std::runtime_error& error) {
            throw std::runtime_error("Dictionary line " + std::to_string(number) + ": " + error.what());
        }
        if (newline == remaining.npos) return entries;
        remaining.remove_prefix(newline + 1);
    }
}
} // namespace

Overrides load_overrides(const Dictionaries& dictionaries, json_object* lexicon, json_object* vocab) {
    Overrides result;
    auto add = [&](const std::filesystem::path& path, const std::string& source) {
        try {
            // Validate even shadowed entries. merge transfers only keys absent from higher layers.
            result.merge(load_file(path, source, lexicon, vocab));
        } catch (const std::runtime_error& error) {
            throw std::runtime_error(source + ": " + error.what());
        }
    };
    if (!dictionaries.application.empty()) add(dictionaries.application, "application");
    if (!dictionaries.user.empty()) add(dictionaries.user, "user");
    for (size_t i = 0; i < dictionaries.packs.size(); ++i) add(dictionaries.packs[i], "pack:" + std::to_string(i + 1));
    return result;
}
} // namespace kitten
