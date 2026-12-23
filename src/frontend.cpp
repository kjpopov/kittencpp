#include "frontend.hpp"
#include "kitten.hpp"
#include <algorithm>
#include <array>
#include <exception>
#include <json-c/json.h>
#include <md4c.h>
#include <stdexcept>

namespace kitten {
namespace {
using namespace std::literals;
using std::string_view;

// Capture source slices, never Markdown destinations or generated markup. Only
// the parser runs inside C callbacks; inference happens after md_parse returns.
struct Slice {
    size_t begin, size;
    char pause;
};
struct Markdown {
    string_view source;
    std::vector<Slice> slices;
    std::exception_ptr error;
    bool code = false;

    void pause(char mark) {
        if (!slices.empty() && (!slices.back().pause || mark == '.')) slices.back().pause = mark;
    }

    explicit Markdown(string_view text) : source(text) {
        MD_PARSER parser{};
        parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS;
        parser.enter_block = [](MD_BLOCKTYPE type, void*, void* ctx) {
            if (type == MD_BLOCK_CODE) static_cast<Markdown*>(ctx)->code = true;
            return 0;
        };
        parser.leave_block = [](MD_BLOCKTYPE type, void*, void* ctx) {
            auto& md = *static_cast<Markdown*>(ctx);
            if (type == MD_BLOCK_CODE) md.code = false;
            md.pause(type == MD_BLOCK_TD || type == MD_BLOCK_TH ? ',' : '.');
            return 0;
        };
        parser.enter_span = parser.leave_span = [](MD_SPANTYPE, void*, void*) { return 0; };
        parser.text = [](MD_TEXTTYPE type, const char* p, MD_SIZE len, void* ctx) {
            auto& md = *static_cast<Markdown*>(ctx);
            if (type == MD_TEXT_BR) md.pause('.');
            if (md.code || (type != MD_TEXT_NORMAL && type != MD_TEXT_CODE && type != MD_TEXT_ENTITY)) return 0;
            // Inline code can also generate synthetic whitespace outside the source.
            const auto offset = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(md.source.data());
            if (offset > md.source.size() || len > md.source.size() - offset) return 0;
            try {
                md.slices.push_back({offset, len, 0});
            } catch (...) {
                md.error = std::current_exception();
                return 1;
            }
            return 0;
        };
        if (md_parse(text.data(), static_cast<MD_SIZE>(text.size()), &parser, this)) {
            if (error) std::rethrow_exception(error);
            throw std::runtime_error("Markdown parsing failed");
        }
    }
};

bool digit(char c) { return c >= '0' && c <= '9'; }

// Return the English spelling and the length in original UTF-8 bytes.
char fold(string_view s, size_t& width) {
    width = 1;
    const char c = s.front();
    if (c >= 'a' && c <= 'z') return c;
    if (c >= 'A' && c <= 'Z') return static_cast<char>(c + ('a' - 'A'));
    if (c == '\'') return c;
    if (s.starts_with("’")) {
        width = 3;
        return '\'';
    }
    if (s.size() >= 2 && s[0] == '\xc3') {
        const auto second = static_cast<unsigned char>(s[1]);
        if (second >= 0x80 && second < 0xc0) {
            width = 2;
            return "aaaaaa ceeeeiiiidnooooo ouuuuy y"[second & 31U];
        }
    }
    return 0;
}

string_view lookup(json_object* lexicon, string_view key) {
    auto* entry = json_object_object_get(lexicon, std::string(key).c_str());
    if (!json_object_is_type(entry, json_type_string)) return {};
    return json_object_get_string(entry);
}

std::string pronounce(json_object* lexicon, string_view word) {
    if (auto phones = lookup(lexicon, word); !phones.empty()) return std::string(phones);
    // Prefer a pair of known words for joined names such as englishonly.
    for (size_t cut = word.size(); cut >= 6; --cut) {
        auto left = lookup(lexicon, word.substr(0, cut - 3));
        auto right = lookup(lexicon, word.substr(cut - 3));
        if (!left.empty() && !right.empty()) return std::string(left) + " " + std::string(right);
    }
    constexpr string_view names[]{"ˈA",  "bˈi", "sˈi", "dˈi", "ˈi",       "ˈɛf",  "ʤˈi", "ˈAʧ",  "ˈI",
                                  "ʤˈA", "kˈA", "ˈɛl", "ˈɛm", "ˈɛn",      "ˈO",   "pˈi", "kjˈu", "ˈɑɹ",
                                  "ˈɛs", "tˈi", "jˈu", "vˈi", "dˈʌbəlju", "ˈɛks", "wˈI", "zˈi"};
    std::string result;
    for (char ch : word) {
        if (ch < 'a' || ch > 'z') continue;
        if (!result.empty()) result += ' ';
        result += names[ch - 'a'];
    }
    return result;
}

std::string number(json_object* lexicon, string_view digits) {
    constexpr string_view small[]{"zero",     "one",     "two",     "three",     "four",     "five",    "six",
                                  "seven",    "eight",   "nine",    "ten",       "eleven",   "twelve",  "thirteen",
                                  "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"};
    constexpr string_view tens[]{"", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};
    std::string result;
    auto add = [&](string_view key) {
        if (!result.empty()) result += ' ';
        result += pronounce(lexicon, key);
    };
    if (digits.size() > 6 || digits.front() == '0') {
        for (char c : digits) add(small[c - '0']);
        return result;
    }
    int value = 0;
    for (char c : digits) value = value * 10 + c - '0';
    auto group = [&](int n) {
        if (n >= 100) {
            add(small[n / 100]);
            add("hundred");
            n %= 100;
        }
        if (n >= 20) {
            add(tens[n / 10]);
            n %= 10;
        }
        if (n) add(small[n]);
    };
    if (value >= 1000) {
        group(value / 1000);
        add("thousand");
    }
    group(value % 1000);
    return result;
}

struct Unit {
    size_t begin, end;
    std::string phones;
    char punctuation = 0;
};

template <class Emit> void scan(string_view text, json_object* lexicon, Emit emit) {
    constexpr size_t max_word_size = 32;
    std::string word;
    size_t begin = 0, end = 0, previous_end = 0;
    auto finish_word = [&] {
        if (word.empty()) return;
        // An apostrophe belongs to the word only if another letter followed it.
        if (word.back() == '\'') word.pop_back();
        emit(Unit{begin, end, pronounce(lexicon, word)});
        word.clear();
    };
    for (auto [base, size, pause] : Markdown(text).slices) {
        // MD4C omits emphasis markers between text slices. Only bridge those
        // gaps: links, code delimiters and line breaks still separate words.
        if (base < previous_end || text.substr(previous_end, base - previous_end).find_first_not_of("*_") != text.npos)
            finish_word();
        previous_end = base + size;
        const auto s = text.substr(base, size);
        for (size_t i = 0; i < size;) {
            const auto start = i;
            const auto rest = s.substr(i);
            if ((i == 0 || word.empty()) &&
                (rest.starts_with("https://") || rest.starts_with("http://") || rest.starts_with("www."))) {
                finish_word();
                i = s.find_first_of(" \t\n<>\"", i);
                continue;
            }
            size_t width;
            const char ch = fold(rest, width);
            if (ch >= 'a' && ch <= 'z') {
                if (word.empty()) begin = base + i;
                word += ch;
                i += width;
                end = base + i;
                if (word.size() == max_word_size) finish_word();
                continue;
            }
            if (ch == '\'' && !word.empty() && word.back() != '\'' && word.size() + 1 < max_word_size) {
                word += ch;
                i += width;
                continue;
            }
            finish_word();
            if (digit(s[i])) {
                while (i < size && digit(s[i]) && i - start < 24) ++i;
                auto phones = number(lexicon, s.substr(start, i - start));
                if (i + 1 < size && s[i] == '.' && digit(s[i + 1])) {
                    phones += " " + pronounce(lexicon, "point");
                    ++i;
                    while (i < size && digit(s[i]) && i - start < 32) phones += " " + number(lexicon, s.substr(i++, 1));
                }
                if (i < size && s[i] == '%') {
                    phones += " " + pronounce(lexicon, "percent");
                    ++i;
                }
                emit(Unit{base + start, base + i, std::move(phones)});
                continue;
            }
            string_view symbol;
            char mark = 0;
            if (rest.starts_with("&amp;")) {
                symbol = "and";
                width = 5;
            } else if (s[i] == '&' && s.ends_with(';') && i == 0)
                width = size;
            else if (s[i] == '&')
                symbol = "and";
            else if (s[i] == '+')
                symbol = "plus";
            else if (rest.starts_with("×")) {
                symbol = "times";
                width = 2;
            } else if (rest.starts_with("—") || rest.starts_with("–")) {
                mark = ',';
                width = 3;
            } else if (rest.starts_with("…")) {
                mark = '.';
                width = 3;
            } else if (".,!?:;"sv.find(s[i]) != s.npos)
                mark = s[i];
            i += width;
            if (!symbol.empty()) emit(Unit{base + start, base + i, pronounce(lexicon, symbol)});
            if (mark) emit(Unit{0, 0, {}, mark});
        }
        if (pause) {
            finish_word();
            emit(Unit{0, 0, {}, pause});
        }
    }
    finish_word();
}
} // namespace

void encode(string_view text, json_object* lexicon, json_object* vocab, const std::function<void(Tokens&)>& emit) {
    if (text.size() > max_input_bytes) throw std::runtime_error("Input exceeds 1 MiB");
    if (text.empty() || text.find('\0') != text.npos)
        throw std::runtime_error("Expected nonempty text without NUL bytes");
    Tokens chunk;
    bool spoken = false;
    auto id = [&](string_view symbol) {
        auto* entry = json_object_object_get(vocab, std::string(symbol).c_str());
        if (!json_object_is_type(entry, json_type_int) || json_object_get_int(entry) < 1 ||
            json_object_get_int(entry) > 177)
            throw std::runtime_error("Invalid phoneme in model vocabulary");
        return json_object_get_int64(entry);
    };
    auto flush = [&] {
        if (chunk.spans.empty()) return;
        chunk.ids.insert(chunk.ids.end(), {10, 0});
        emit(chunk);
        spoken = true;
        chunk = Tokens{};
    };
    char mark = 0;
    auto punctuate = [&] {
        if (mark && !chunk.spans.empty()) chunk.ids.push_back(id(string_view(&mark, 1)));
        if (mark && ".!?"sv.find(mark) != string_view::npos && chunk.ids.size() >= 110) flush();
        mark = 0;
    };
    scan(text, lexicon, [&](const Unit& unit) {
        if (unit.punctuation) {
            if (!mark || ",;:"sv.find(mark) != string_view::npos) mark = unit.punctuation;
            return;
        }
        punctuate();
        std::vector<int64_t> ids;
        for (size_t i = 0; i < unit.phones.size();) {
            const auto start = i++;
            while (i < unit.phones.size() && (static_cast<unsigned char>(unit.phones[i]) & 0xc0U) == 0x80) ++i;
            ids.push_back(id(string_view(unit.phones).substr(start, i - start)));
        }
        if (ids.empty() || ids.size() > 508) throw std::runtime_error("Invalid pronunciation length");
        if (chunk.ids.size() + ids.size() + 1 > 240) flush();
        if (!chunk.spans.empty()) chunk.ids.push_back(id(" "));
        auto first = chunk.ids.size();
        chunk.ids.insert(chunk.ids.end(), ids.begin(), ids.end());
        chunk.spans.push_back({first, chunk.ids.size(), unit.begin, unit.end});
    });
    punctuate();
    flush();
    if (!spoken) throw std::runtime_error("No speakable English text in input");
}
} // namespace kitten
