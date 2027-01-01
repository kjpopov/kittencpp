#include "frontend.hpp"
#include "kitten.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <deque>
#include <exception>
#include <initializer_list>
#include <json-c/json.h>
#include <md4c.h>
#include <span>
#include <stdexcept>
#ifdef KITTEN_GRAMMAR
#include <chrono>
#include <kitten_text_processing/normalizer.hpp>
#include <regex>
#endif

namespace kitten {
namespace {
using namespace std::literals;
using std::string_view;

// Capture source slices, never Markdown destinations or generated markup. Only
// the parser runs inside C callbacks; inference happens after md_parse returns.
struct Slice {
    size_t begin, size;
    char pause;
    bool entity, literal;
    bool paragraph_end = false, soft_break = false;
};
struct Markdown {
    string_view source;
    const std::stop_token& stop;
    std::vector<Slice> slices;
    std::exception_ptr error;
    bool code = false;

    void pause(char mark) {
        if (!slices.empty() && (!slices.back().pause || mark == '.')) slices.back().pause = mark;
    }

    Markdown(string_view text, const std::stop_token& token) : source(text), stop(token) {
        MD_PARSER parser{};
        parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS;
        parser.enter_block = [](MD_BLOCKTYPE type, void*, void* ctx) {
            if (type == MD_BLOCK_CODE) static_cast<Markdown*>(ctx)->code = true;
            return 0;
        };
        parser.leave_block = [](MD_BLOCKTYPE type, void*, void* ctx) {
            auto& md = *static_cast<Markdown*>(ctx);
            if (type == MD_BLOCK_CODE) md.code = false;
            const bool cell = type == MD_BLOCK_TD || type == MD_BLOCK_TH;
            md.pause(cell ? ',' : '.');
            if (!cell && !md.slices.empty()) md.slices.back().paragraph_end = true;
            return 0;
        };
        parser.enter_span = parser.leave_span = [](MD_SPANTYPE, void*, void*) { return 0; };
        parser.text = [](MD_TEXTTYPE type, const char* p, MD_SIZE len, void* ctx) {
            auto& md = *static_cast<Markdown*>(ctx);
            if (md.stop.stop_requested()) return 1;
            if (type == MD_TEXT_BR) md.pause('.');
            if (type == MD_TEXT_SOFTBR && !md.slices.empty()) md.slices.back().soft_break = true;
            if (md.code || (type != MD_TEXT_NORMAL && type != MD_TEXT_CODE && type != MD_TEXT_ENTITY)) return 0;
            // Inline code can also generate synthetic whitespace outside the source.
            const auto offset = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(md.source.data());
            try {
                if (offset <= md.source.size() && len <= md.source.size() - offset) {
                    md.slices.push_back({offset, len, 0, type == MD_TEXT_ENTITY, type == MD_TEXT_CODE});
                } else if (type == MD_TEXT_CODE && !md.slices.empty()) {
                    // Keep a boundary for a newline-only span without inventing a source range.
                    const auto& last = md.slices.back();
                    md.slices.push_back({last.begin + last.size, 0, 0, false, true});
                }
            } catch (...) {
                md.error = std::current_exception();
                return 1;
            }
            return 0;
        };
        if (md_parse(text.data(), static_cast<MD_SIZE>(text.size()), &parser, this)) {
            if (error) std::rethrow_exception(error);
            check_stop(stop);
            throw std::runtime_error("Markdown parsing failed");
        }
    }
};

// MD4C recognizes the syntax of a reference but leaves validation and
// decoding to the renderer. Unknown names stay literal, as in CommonMark.
std::string decode_entity(string_view ref) {
    if (!ref.starts_with("&#")) {
        struct Entry {
            string_view name, value;
        };
        static constexpr Entry names[]{
#include "entities.inc"
        };
        auto it = std::lower_bound(std::begin(names), std::end(names), ref,
                                   [](const Entry& e, string_view key) { return e.name < key; });
        return std::string(it != std::end(names) && it->name == ref ? it->value : ref);
    }
    auto digits = ref.substr(2, ref.size() - 3);
    const bool hex = digits.starts_with('x') || digits.starts_with('X');
    if (hex) digits.remove_prefix(1);
    unsigned cp = 0;
    auto [ptr, error] = std::from_chars(digits.data(), digits.data() + digits.size(), cp, hex ? 16 : 10);
    if (error != std::errc{} || ptr != digits.data() + digits.size() || cp == 0 || cp > 0x10ffff ||
        (cp >= 0xd800 && cp <= 0xdfff))
        return "�";
    if (cp < 0x80) return std::string(1, static_cast<char>(cp));
    auto tail = [](unsigned bits) { return static_cast<char>(0x80U | (bits & 63U)); };
    if (cp < 0x800) return {static_cast<char>(0xc0U | (cp >> 6U)), tail(cp)};
    if (cp < 0x10000) return {static_cast<char>(0xe0U | (cp >> 12U)), tail(cp >> 6U), tail(cp)};
    return {static_cast<char>(0xf0U | (cp >> 18U)), tail(cp >> 12U), tail(cp >> 6U), tail(cp)};
}

// Join references and emphasis before scanning so a phrase can span several
// callbacks. Ordinary slices need no copy or offset table.
struct DecodedRun {
    std::string decoded;
    struct Range {
        size_t begin, end;
    };
    std::vector<Range> source_bytes;
    size_t base;
    string_view original;
    char pause;
    bool literal, paragraph_end, soft_break;

    DecodedRun(string_view source, std::span<const Slice>& remaining, const std::stop_token& stop)
        : base(remaining.front().begin) {
        size_t count = 1;
        while (count < remaining.size()) {
            const auto& prev = remaining[count - 1];
            const auto& next = remaining[count];
            const auto end = prev.begin + prev.size;
            if (prev.pause || prev.literal || next.literal || next.begin < end) break;
            if (source.substr(end, next.begin - end).find_first_not_of("*_") != source.npos) break;
            ++count;
        }
        auto run = remaining.first(count);
        remaining = remaining.subspan(count);
        pause = run.back().pause;
        paragraph_end = run.back().paragraph_end;
        soft_break = run.back().soft_break;
        literal = run.front().literal;
        if (count == 1 && !run.front().entity) {
            original = source.substr(base, run.front().size);
            return;
        }
        for (auto slice : run) {
            check_stop(stop);
            const auto raw = source.substr(slice.begin, slice.size);
            if (slice.entity) {
                const auto value = decode_entity(raw);
                if (value != raw) {
                    decoded += value;
                    source_bytes.insert(source_bytes.end(), value.size(), Range{slice.begin, slice.begin + slice.size});
                    continue;
                }
            }
            decoded += raw;
            for (size_t i = 0; i < raw.size(); ++i) source_bytes.push_back({slice.begin + i, slice.begin + i + 1});
        }
    }

    string_view text() const { return source_bytes.empty() ? original : string_view(decoded); }
    size_t start(size_t i) const { return source_bytes.empty() ? base + i : source_bytes[i].begin; }
    size_t end(size_t i) const { return source_bytes.empty() ? base + i : source_bytes[i - 1].end; }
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

Pronunciation resolve(json_object* lexicon, string_view word) {
    if (auto phones = lookup(lexicon, word); !phones.empty()) return {std::string(phones), "builtin"};
    // Prefer a pair of known words for joined names such as englishonly.
    for (size_t cut = word.size(); cut >= 6; --cut) {
        auto left = lookup(lexicon, word.substr(0, cut - 3));
        auto right = lookup(lexicon, word.substr(cut - 3));
        if (!left.empty() && !right.empty()) return {std::string(left) + " " + std::string(right), "compound"};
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
    return {std::move(result), "spelling"};
}

std::string pronounce(json_object* lexicon, string_view word) { return resolve(lexicon, word).phones; }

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
    bool block_end = false;
    bool paragraph_end = false;
    std::string source = "generated";
    std::string spelling{};
    std::string key{};
};

bool phrase_start(string_view before) {
    return before.empty() || " (\"'[{\t:;"sv.find(before.back()) != string_view::npos || before.ends_with("“") ||
           before.ends_with("—") || before.ends_with("–") || before.ends_with("\u00a0");
}

bool prose_start(string_view before) {
    return phrase_start(before) || before.ends_with("‘") || (!before.empty() && ",!?\r\n"sv.contains(before.back()));
}

// Leave sentence punctuation outside version and multiplier highlights.
bool prose_end(string_view after) {
    if (after.starts_with("...") || after.starts_with("…"))
        after.remove_prefix(3);
    else if (after.starts_with('.'))
        after.remove_prefix(1);
    return after.empty() || " \t\r\n,;:!?)]}\"'"sv.contains(after.front()) || after.starts_with("—") ||
           after.starts_with("–") || after.starts_with("”") || after.starts_with("’") || after.starts_with("\u00a0");
}

// Look across visible slices (e.g. 2x [3](url)), stopping at Markdown pauses.
// Decode only the references we reach, without building another source map.
bool numeric_operand(string_view after, string_view source, std::span<const Slice> remaining) {
    std::string entity;
    const auto advance = [&](bool skip_space) {
        for (;;) {
            if (skip_space) {
                while (!after.empty() && (" \t\r\n"sv.contains(after.front()) || after.starts_with("\u00a0")))
                    after.remove_prefix(after.starts_with("\u00a0") ? 2 : 1);
            }
            if (!after.empty() || remaining.empty()) return;
            const auto& slice = remaining.front();
            after = source.substr(slice.begin, slice.size);
            if (slice.entity) {
                entity = decode_entity(after);
                after = entity;
            }
            remaining = slice.pause ? std::span<const Slice>{} : remaining.subspan(1);
        }
    };
    // Parentheses and unary signs can precede the number in either order.
    for (;;) {
        advance(true);
        if (after.starts_with('(') || after.starts_with('+') || after.starts_with('-'))
            after.remove_prefix(1);
        else if (after.starts_with("−"))
            after.remove_prefix(3);
        else
            break;
    }
    if (after.starts_with('.')) {
        after.remove_prefix(1);
        advance(false);
    }
    return !after.empty() && digit(after.front());
}

// Keep both operands and the operator separate in expressions such as 2×3 or 2x 3.
size_t multiplier_suffix(string_view previous, string_view before, string_view after, string_view source,
                         std::span<const Slice> remaining) {
    const size_t width = after.starts_with('x') ? 1 : after.starts_with("×") ? 2 : 0;
    if (!width) return 0;
    std::string prefix;
    if (before.size() < 2 && !previous.empty()) {
        prefix = previous;
        prefix += before;
        before = prefix;
    }
    if (!prose_start(before)) return 0;
    // Avoid consuming just the tail of a grouped number or clock time.
    if (before.size() >= 2 && ",:"sv.contains(before.back()) && digit(before[before.size() - 2])) return 0;
    after.remove_prefix(width);
    return prose_end(after) && !numeric_operand(after, source, remaining) ? width : 0;
}

// Require an explicit prefix to leave decimals and dotted addresses alone.
string_view software_version(string_view text) {
    size_t end = 1;
    for (int component = 0; component < 3; ++component) {
        const size_t begin = end;
        while (end < text.size() && digit(text[end])) {
            if (end - begin == 6) return {};
            ++end;
        }
        if (end == begin) return {};
        const auto after = text.substr(end);
        if (after.size() > 1 && after.front() == '.' && digit(after[1])) {
            ++end;
            continue;
        }
        if (component > 0 && prose_end(after)) return text.substr(0, end);
        return {};
    }
    return {};
}

std::string version_phones(json_object* lexicon, string_view version) {
    auto phones = pronounce(lexicon, "version");
    version.remove_prefix(1);
    while (true) {
        const auto dot = version.find('.');
        phones += " " + number(lexicon, version.substr(0, dot));
        if (dot == version.npos) return phones;
        phones += " " + pronounce(lexicon, "point");
        version.remove_prefix(dot + 1);
    }
}

// Only consume the period when a title precedes a capitalized name in the same visible run.
string_view title_phones(string_view title, string_view after) {
    if (after.starts_with("\u00a0"))
        after.remove_prefix(2);
    else if (after.starts_with(' ') || after.starts_with('\t'))
        after.remove_prefix(1);
    else
        return {};
    if (after.empty()) return {};
    // Only initials that start a speakable word can introduce a name.
    if (after.front() < 'A' || after.front() > 'Z') {
        size_t width;
        const auto initial = after.substr(0, 2);
        if (initial < "À" || initial > "Þ" || fold(after, width) < 'a') return {};
    }
    if (title == "Dr") return "dˈɑktəɹ";
    if (title == "Prof") return "pɹəfˈɛsəɹ";
    if (title == "Mr") return "mˈɪstəɹ";
    if (title == "Mrs") return "mˈɪsᵻz";
    if (title == "Ms") return "mˈɪz";
    return {};
}

#ifdef KITTEN_GRAMMAR
// Group whole digits so the grammar reads 1200 as a quantity, not a year.
std::string grouped(std::string value) {
    if (value.find(',') == value.npos) {
        auto digits = value.substr(0, value.find('.')).size();
        while (digits > 3) {
            digits -= 3;
            value.insert(digits, 1, ',');
        }
    }
    return value;
}

std::string measurement(const Grammar& grammar, const std::cmatch& match) {
    static constexpr std::pair<string_view, string_view> units[] = {
        {"mm", "millimeter"}, {"cm", "centimeter"}, {"m", "meter"},     {"km", "kilometer"},
        {"mg", "milligram"},  {"g", "gram"},        {"kg", "kilogram"}, {"ms", "millisecond"},
        {"ml", "milliliter"}, {"mL", "milliliter"}, {"l", "liter"},     {"L", "liter"}};
    const auto suffix = match[3].str();
    for (const auto& [symbol, name] : units) {
        if (symbol != suffix) continue;
        const auto last = match[2].str();
        std::string spoken;
        if (match[1].matched) spoken = grammar(grouped(match[1].str())) + " to ";
        spoken += grammar(grouped(last)) + " ";
        spoken += name;
        if (last != "1") spoken += 's';
        return spoken;
    }
    return {};
}

// The grammar accepts impossible dates. The pattern below already guarantees
// four year digits and two digits each for month and day.
bool valid_date(const char* date) {
    int year = 0;
    unsigned month = 0, day = 0;
    std::from_chars(date, date + 4, year);
    std::from_chars(date + 5, date + 7, month);
    std::from_chars(date + 8, date + 10, day);
    return std::chrono::year_month_day{std::chrono::year{year}, std::chrono::month{month}, std::chrono::day{day}}.ok();
}

// The grammar returns text without alignment. Feed it one bounded expression at
// a time so all expanded words share a source range and stay in the same chunk.
std::cmatch expression(string_view text, size_t pos) {
    const auto rest = text.substr(pos);
    if (!digit(rest.front()) && !rest.starts_with('$') && !rest.starts_with("€") && !rest.starts_with("£")) return {};
    const auto before = text.substr(0, pos);
    if (!phrase_start(before)) return {};
    // Captures: optional lower endpoint, final value, unit, calendar date, 24-hour clock.
    static const std::string integer = R"((?:[1-9][0-9]{0,2}(?:,[0-9]{3}){1,2}|0|[1-9][0-9]{0,8}))";
    static const std::string quantity = "(" + integer + R"((?:\.[0-9]{1,6})?))";
    static const std::string space = R"((?: |\xC2\xA0)?)";
    static const std::regex pattern(
        R"((?:\$|€|£))" + integer + R"((?:\.[0-9]{1,2})?(?:(?: |\xC2\xA0)(?:million|billion|trillion)\b)?)" +
        R"(|(?:0?[1-9]|1[0-2]):[0-5][0-9])" + space + "(?:am|pm|AM|PM)" + "|(?:" + quantity + space + "(?:-|–)" +
        space + ")?" + quantity + space + "([a-zA-Z]{1,2})" +
        R"(|([12][0-9]{3}-[0-9]{2}-[0-9]{2}))"
        R"(|((?:[01][0-9]|2[0-3]):[0-5][0-9]))");
    std::cmatch match;
    const auto prefix = rest.substr(0, 48); // Two 18-byte numbers, en dash, three NBSPs and suffix.
    if (!std::regex_search(prefix.data(), prefix.data() + prefix.size(), match, pattern,
                           std::regex_constants::match_continuous))
        return {};
    if (match[4].matched && !valid_date(match[4].first)) return {};
    const auto length = static_cast<size_t>(match.length());
    const auto after = rest.substr(length);
    if (!after.empty() && " \t\r\n.,;:!?)]}\"'"sv.find(after.front()) == string_view::npos && !after.starts_with("—") &&
        !after.starts_with("–") && !after.starts_with("”") && !after.starts_with("\u00a0"))
        return {};
    if (after.size() >= 2 && (after.front() == '.' || after.front() == ',') && digit(after[1])) return {};
    // Don't pick either end of a timestamp with seconds, even with an AM/PM suffix.
    if (rest.substr(0, length).contains(':') &&
        ((before.size() >= 2 && before.back() == ':' && digit(before[before.size() - 2])) ||
         (after.size() >= 2 && after.front() == ':' && digit(after[1]))))
        return {};
    if (match[5].matched) {
        // Keep the basic number reading for invalid or unsupported AM/PM forms.
        auto suffix = after;
        while (suffix.starts_with(' ') || suffix.starts_with('\t') || suffix.starts_with("\u00a0"))
            suffix.remove_prefix(suffix.starts_with("\u00a0") ? 2 : 1);
        static const std::regex meridiem(R"([aApP]\.?[mM]\b)");
        if (std::regex_search(suffix.begin(), suffix.end(), meridiem, std::regex_constants::match_continuous))
            return {};
    }
    return match;
}

std::string normalize(const kitten_text_processing::Normalizer& grammar, std::string phrase, HourStyle hour_style) {
    // The grammar would say “seventeen o'clock” for 17:00.
    if (phrase.size() == 5 && phrase.ends_with(":00")) {
        if (phrase == "00:00") return "midnight";
        if (phrase == "12:00") return "noon";
        if (hour_style == HourStyle::am_pm) {
            // The clock pattern has already checked both hour digits and the 00–23 range.
            const int hour = (phrase[0] - '0') * 10 + (phrase[1] - '0');
            return grammar.normalize_text(std::to_string(hour % 12) + (hour < 12 ? ":00 AM" : ":00 PM"));
        }
        if (phrase.front() == '0') return "oh " + grammar.normalize_text(phrase.substr(1, 1)) + " hundred";
        return grammar.normalize_text(phrase.substr(0, 2)) + " hundred";
    }
    if (auto space = phrase.find("\u00a0"); space != phrase.npos) phrase.replace(space, 2, 1, ' ');
    const auto separator = phrase.find(' ');
    if (digit(phrase.front()) || separator == phrase.npos) return grammar.normalize_text(phrase);

    // With a magnitude, read the fraction as a decimal. Normalize the
    // grouped number alone: the grammar misorders the unit for "$1200 million".
    const auto first = phrase.find_first_of("0123456789");
    const auto value = grouped(phrase.substr(first, separator - first));
    const auto unit = phrase.starts_with('$') ? " dollars" : phrase.starts_with("£") ? " pounds" : " euros";
    return grammar.normalize_text(value) + phrase.substr(separator) + unit;
}

std::string expand(json_object* lexicon, const Grammar& grammar, const std::cmatch& match) {
    const auto spoken = match[3].matched ? measurement(grammar, match) : grammar(match.str());
    std::string result;
    string_view rest(spoken);
    while (!rest.empty()) {
        const auto word = rest.substr(0, rest.find(' '));
        if (!result.empty()) result += ' ';
        if (word == "AM" || word == "PM") {
            result += word == "AM" ? "ˈA ˈɛm" : "pˈi ˈɛm";
        } else {
            if (word.empty() || word.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != word.npos) return {};
            result += pronounce(lexicon, word);
        }
        rest.remove_prefix(std::min(rest.size(), word.size() + 1));
    }
    return result;
}
#endif

template <class Emit>
void scan(string_view text, std::span<const Slice> remaining, json_object* lexicon,
          [[maybe_unused]] const Grammar& grammar, const std::stop_token& stop, Emit emit,
          const Overrides& overrides = {}, const std::function<void()>& code_boundary = {}) {
    std::string word, spelling;
    size_t begin = 0, end = 0;
    bool literal = false;
    auto finish_word = [&](string_view title = {}) {
        if (word.empty()) return true;
        // An apostrophe belongs to the word only if another letter followed it.
        if (word.back() == '\'') {
            word.pop_back();
            spelling.pop_back();
        }
        const auto match = overrides.find(word);
        Pronunciation reading;
        if (match != overrides.end())
            reading = match->second;
        else if (!title.empty())
            reading = {std::string(title), "context"};
        else
            reading = resolve(lexicon, word);
        Unit unit{begin, end, std::move(reading.phones)};
        if (!literal) unit.key = word;
        word.clear();
        unit.source = std::move(reading.source);
        if (unit.source == "spelling") unit.spelling = std::move(spelling);
        spelling.clear();
        return emit(std::move(unit));
    };
    // A link can split a grouped number (1,[200x](url)). Keep only enough visible
    // bytes for a digit and separator or a UTF-8 opening quote, never the URL.
    std::string previous;
    while (!remaining.empty()) {
        const DecodedRun run(text, remaining, stop);
        literal = run.literal;
        // Inline code can consist entirely of unspoken symbols or whitespace.
        if (literal && code_boundary) code_boundary();
        const auto s = run.text();
        size_t word_start = 0;
        const auto size = s.size();
        for (size_t i = 0; i < size;) {
            check_stop(stop);
            const auto start = i;
            const auto rest = s.substr(i);
            const bool boundary = i == 0 || run.start(i) != run.end(i);
            if ((boundary || word.empty()) &&
                (rest.starts_with("https://") || rest.starts_with("http://") || rest.starts_with("www."))) {
                if (!finish_word()) return;
                i = s.find_first_of(" \t\n<>\"", i);
                continue;
            }
            if (!literal && word.empty() && (s[i] == 'v' || s[i] == 'V') && prose_start(s.substr(0, i))) {
                if (const auto version = software_version(rest); !version.empty()) {
                    i += version.size();
                    if (!emit(Unit{run.start(start), run.end(i), version_phones(lexicon, version)})) return;
                    continue;
                }
            }
#ifdef KITTEN_GRAMMAR
            if (grammar && !run.literal) {
                if (auto phrase = expression(s, i); !phrase.empty()) {
                    if (auto phones = expand(lexicon, grammar, phrase); !phones.empty()) {
                        if (!finish_word()) return;
                        i += static_cast<size_t>(phrase.length());
                        if (!emit(Unit{run.start(start), run.end(i), std::move(phones)})) return;
                        continue;
                    }
                }
            }
#endif
            size_t width;
            const char ch = fold(rest, width);
            if (ch >= 'a' && ch <= 'z') {
                // A single &fjlig; expands to two letters. Never split it
                // between rows, which would leave the second range empty.
                if (word.size() + 1 == max_word_size && i + width < size &&
                    run.end(i + width) == run.end(i + width + 1) && !finish_word())
                    return;
                if (word.empty()) {
                    word_start = i;
                    begin = run.start(i);
                }
                word += ch;
                spelling += rest.front() >= 'A' && rest.front() <= 'Z' ? rest.front() : ch;
                i += width;
                end = run.end(i);
                if (word.size() == max_word_size && !finish_word()) return;
                continue;
            }
            if (ch == '\'' && !word.empty() && word.back() != '\'' && word.size() + 1 < max_word_size) {
                word += ch;
                spelling += ch;
                i += width;
                continue;
            }
            if (s[i] == '.' && !literal && !word.empty()) {
                const auto before = s.substr(0, word_start);
                if (auto title = title_phones(s.substr(word_start, i - word_start), rest.substr(1));
                    !title.empty() && (phrase_start(before) || before.ends_with("‘"))) {
                    end = run.end(++i);
                    if (!finish_word(title)) return;
                    continue;
                }
            }
            if (!finish_word()) return;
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
                } else if (!literal) {
                    const auto following = run.pause ? std::span<const Slice>{} : remaining;
                    if (const auto suffix =
                            multiplier_suffix(previous, s.substr(0, start), s.substr(i), text, following)) {
                        phones += " " + pronounce(lexicon, "times");
                        i += suffix;
                    }
                }
                if (!emit(Unit{run.start(start), run.end(i), std::move(phones)})) return;
                continue;
            }
            string_view symbol;
            char mark = 0;
            if (s[i] == '&')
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
            if (!symbol.empty() && !emit(Unit{run.start(start), run.end(i), pronounce(lexicon, symbol)})) return;
            if (mark && !emit(Unit{0, 0, {}, mark})) return;
        }
        if (!finish_word()) return;
        if (run.pause && !emit(Unit{0, 0, {}, run.pause, run.pause == '.', run.paragraph_end})) return;
        if (run.pause || run.soft_break) {
            previous.clear();
        } else if (!remaining.empty()) {
            previous += s.substr(size > 3 ? size - 3 : 0);
            if (previous.size() > 3) previous.erase(0, previous.size() - 3);
        }
    }
}

// Skip complete blocks without pronouncing them. A hard line break pauses
// like a period but still belongs to the same Markdown paragraph.
std::span<const Slice> skip_blocks(std::span<const Slice> slices, size_t byte) {
    size_t skip = 0;
    for (size_t i = 0; i < slices.size(); ++i) {
        const auto& slice = slices[i];
        if (slice.begin + slice.size > byte) break;
        if (slice.paragraph_end) skip = i + 1;
    }
    return slices.subspan(skip);
}

// Search with the same scanner that emits highlights. Remember only offsets,
// even when a single sentence spans the entire document.
size_t resume_offset(string_view text, std::span<const Slice> slices, json_object* lexicon, const Grammar& grammar,
                     const std::stop_token& stop, ResumeFrom resume) {
    if (resume.boundary == ResumeBoundary::word || slices.empty() || slices.front().begin >= resume.byte)
        return resume.byte;
    size_t start = 0, previous = 0;
    size_t result = text.size();
    scan(text, slices, lexicon, grammar, stop, [&](const Unit& unit) {
        if (unit.punctuation) {
            if (unit.paragraph_end ||
                (resume.boundary == ResumeBoundary::sentence && ".!?"sv.find(unit.punctuation) != string_view::npos))
                start = previous;
        } else if (unit.end > resume.byte) {
            result = start;
            return false;
        } else {
            previous = unit.end;
        }
        return true;
    });
    return result;
}

// Only use nearby, visible words. A missing cue leaves the model's dictionary
// reading intact. The left and right windows start with the nearest word.
struct Context {
    std::array<std::string, 4> left;
    std::deque<Unit> words;
    static constexpr size_t lookahead = 6;

    string_view alternative() const {
        const auto& word = words.front().key;
        const auto& prev = left[0];
        const auto next = words.size() > 1 ? string_view(words[1].key) : string_view{};
        const auto one_of = [](string_view s, std::initializer_list<string_view> choices) {
            return std::ranges::find(choices, s) != choices.end();
        };
        const auto auxiliary = [&](string_view s) {
            return one_of(s, {"will",   "would",    "can",       "could",    "should", "must",  "may",     "might",
                              "please", "to",       "do",        "does",     "did",    "don't", "doesn't", "didn't",
                              "i'll",   "you'll",   "he'll",     "she'll",   "it'll",  "we'll", "they'll", "won't",
                              "can't",  "couldn't", "shouldn't", "wouldn't", "mustn't"});
        };
        // “Due to wind” and “exposure to lead” use a preposition.
        const bool noun =
            prev == "to" && one_of(left[1], {"due", "owing", "thanks", "exposed", "exposure", "allergic"});
        const bool verb = auxiliary(prev);
        if (word == "wind") {
            if (noun) return "wˈɪnd";
            if (verb || one_of(next, {"up", "down", "the", "a", "your", "my", "it"})) return {};
            if (one_of(prev, {"the", "a", "in", "cold", "strong", "warm", "light", "gentle", "high", "cool", "north",
                              "south", "east", "west"}) ||
                one_of(next,
                       {"blows", "blew", "gusts", "speed", "turbine", "turbines", "farm", "power", "energy", "chill"}))
                return "wˈɪnd";
        }
        if (word == "lead") {
            // In “Can lead be recycled?” the metal is the subject.
            if (verb && one_of(next, {"be", "cause", "harm", "affect", "melt", "damage"})) return {};
            if (noun) return {};
            if (one_of(next,
                       {"paint", "pipes", "pipe", "poisoning", "exposure", "dust", "levels", "metal", "ore", "acid"}))
                return {};
            if (verb || one_of(prev, {"i", "you", "we", "they", "take", "took", "taking"}) ||
                one_of(next, {"the", "us", "them", "me", "singer", "actor", "role", "engineer", "developer", "guitar"}))
                return "lˈid";
        }
        if (word != "read") return {};
        const bool question = one_of(left[1], {"did", "do", "does", "will", "can", "should"}) &&
                              one_of(prev, {"i", "you", "he", "she", "we", "they"});
        if (verb || question || (prev.empty() && one_of(next, {"the", "this", "these"}))) return "ɹˈid";
        // The present tense after he, she or it would be “reads”.
        // Skip intervening adverbs without treating them all as signs of a habit.
        const auto frequency = [&](string_view s) {
            return one_of(s, {"daily", "weekly", "regularly", "always", "usually", "often", "sometimes"});
        };
        const auto before = std::ranges::find_if_not(left, [&](string_view s) {
            return s.ends_with("ly") || frequency(s) || one_of(s, {"never", "just", "still", "already", "not"});
        });
        if (before != left.end()) {
            if (auxiliary(*before)) return "ɹˈid";
            if (one_of(*before, {"he", "she", "it"})) return {};
            // A passive participle stays past even in “will be read every day”.
            if (one_of(*before, {"be", "am", "is", "are", "being", "i'm", "you're", "we're", "they're", "isn't",
                                 "aren't", "wasn't", "weren't"}))
                return {};
        }
        bool habit = false;
        const auto time = [&](string_view a, string_view b) {
            const bool period =
                one_of(b, {"day", "night", "morning", "evening", "afternoon", "week", "weekend", "month", "year"});
            if (frequency(a) || (period && one_of(a, {"each", "every"}))) habit = true;
            return a == "yesterday" || a == "ago" || (a == "last" && period);
        };
        for (size_t i = 0; i < left.size(); ++i) {
            const auto& cue = left[i];
            if (one_of(cue, {"and", "but", "or"})) break;
            if (one_of(cue, {"have", "has", "had", "i've", "you've", "he's", "she's", "it's", "we've", "they've",
                             "haven't", "hasn't", "hadn't", "was", "were", "been"}) ||
                time(cue, i ? string_view(left[i - 1]) : string_view{}))
                return {};
        }
        for (size_t i = 1; i < words.size(); ++i) {
            const auto& cue = words[i].key;
            if (one_of(cue, {"and", "but", "or"})) break;
            if (time(cue, i + 1 < words.size() ? string_view(words[i + 1].key) : string_view{})) return {};
        }
        return habit ? "ɹˈid"sv : string_view{};
    }

    // Resolve before chunk planning and resume filtering, so a click or a
    // chunk boundary cannot erase a word's context. Never buffer a full clause.
    template <class Emit> void drain(bool boundary, const Emit& emit) {
        while (!words.empty()) {
            auto& first = words.front();
            if (first.source == "builtin" && (first.key == "read" || first.key == "lead" || first.key == "wind")) {
                if (!boundary && words.size() <= lookahead) return;
                if (const auto phones = alternative(); !phones.empty()) {
                    first.phones = phones;
                    first.source = "context";
                }
            }
            std::shift_right(left.begin(), left.end(), 1);
            left.front() = std::move(first.key);
            emit(std::move(first));
            words.pop_front();
        }
    }

    template <class Emit> void reset(const Emit& emit) {
        drain(true, emit);
        left = {};
    }

    template <class Emit> void push(Unit unit, const Emit& emit) {
        if (unit.key.empty()) {
            reset(emit);
            emit(std::move(unit));
        } else {
            words.push_back(std::move(unit));
            drain(false, emit);
        }
    }
};

struct WordTokens {
    size_t begin, end;
    std::vector<int64_t> ids;
    std::string source;
    char mark = 0;
    bool block_end = false;

    // Each word needs a space or, for the first word, the initial padding token.
    size_t cost() const { return 1 + ids.size() + (mark ? 1U : 0U); }
};

struct Budget {
    size_t sentence, target, min_tail;
};
constexpr Budget interactive{36, 104, 24}, narration{110, 240, 48};

// Look ahead by one short phrase so a closing sentence can stay with its
// predecessor. Only split at a clause or word when the whole passage won't fit.
size_t choose_break(std::span<const WordTokens> words, size_t total, Budget budget) {
    size_t used = 0, sentence = 0, clause = 0, fallback = 0;
    for (size_t i = 0; i < words.size(); ++i) {
        const auto& word = words[i];
        used += word.cost();
        if (used > budget.target || total - used < budget.min_tail) break;
        fallback = i + 1;
        if (used >= budget.sentence && word.block_end) return fallback;
        if (used >= budget.sentence && !sentence && ".!?"sv.find(word.mark) != string_view::npos) sentence = fallback;
        if (used >= budget.min_tail && word.mark) clause = fallback;
    }
    if (sentence) return sentence;
    if (total <= budget.target) return words.size();
    if (clause) return clause;
    // One indivisible pronunciation can exceed the target on its own.
    return std::max(size_t{1}, fallback);
}
} // namespace

Grammar load_grammar([[maybe_unused]] const std::filesystem::path& dir, HourStyle hour_style) {
    if (hour_style != HourStyle::hundreds && hour_style != HourStyle::am_pm)
        throw std::invalid_argument("Invalid hour style");
#ifdef KITTEN_GRAMMAR
    const auto data = dir / "share/kitten_text_processing";
    if (std::filesystem::exists(data)) {
        return [english = kitten_text_processing::Normalizer(data), hour_style](string_view phrase) {
            return normalize(english, std::string(phrase), hour_style);
        };
    }
#endif
    if (hour_style == HourStyle::am_pm) throw std::runtime_error("AM/PM hour style requires the English grammar");
    return {}; // Legacy explicit model directories have only basic number readings.
}

void encode(string_view text, json_object* lexicon, json_object* vocab, const Grammar& grammar,
            const std::function<void(Tokens&)>& emit, ReadingProfile profile, const std::stop_token& stop,
            ResumeFrom resume, const Overrides& overrides, const G2p& g2p) {
    if (text.size() > max_input_bytes) throw std::runtime_error("Input exceeds 1 MiB");
    if (text.empty() || text.find('\0') != text.npos)
        throw std::runtime_error("Expected nonempty text without NUL bytes");
    if (resume.byte > text.size()) throw std::out_of_range("Resume byte exceeds document length");
    const Markdown md(text, stop);
    const auto slices = skip_blocks(md.slices, resume.byte);
    const auto offset = resume_offset(text, slices, lexicon, grammar, stop, resume);
    if (offset == text.size()) {
        check_stop(stop);
        return;
    }
    auto budget = profile == ReadingProfile::narration ? narration : interactive;
    std::vector<WordTokens> pending;
    size_t total = 0;
    auto flush = [&] {
        const auto count = choose_break(pending, total, budget);
        Tokens chunk;
        for (const auto& word : std::span(pending).first(count)) {
            if (!chunk.spans.empty()) chunk.ids.push_back(token_id(vocab, " "));
            const auto first = chunk.ids.size();
            chunk.ids.insert(chunk.ids.end(), word.ids.begin(), word.ids.end());
            chunk.spans.push_back({first, chunk.ids.size(), word.begin, word.end, word.source});
            if (word.mark) chunk.ids.push_back(token_id(vocab, string_view(&word.mark, 1)));
            total -= word.cost();
        }
        pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(count));
        chunk.ids.insert(chunk.ids.end(), {10, 0});
        emit(chunk);
        if (profile == ReadingProfile::adaptive) budget = narration;
    };
    auto append = [&](Unit unit) {
        if (unit.punctuation) {
            if (pending.empty()) return;
            auto& word = pending.back();
            if (!word.mark) ++total;
            if (!word.mark || ",;:"sv.find(word.mark) != string_view::npos) word.mark = unit.punctuation;
            word.block_end |= unit.block_end;
            return;
        }
        if (unit.end <= offset) return;
        // Wait for all punctuation on the preceding word before choosing a break.
        while (total >= budget.target + budget.min_tail) flush();
        // Preserve case across Markdown. Avoid guessing at initialisms and consonant strings.
        const auto& word = unit.spelling;
        if (g2p && word.size() >= 3 && word.find_first_of("abcdefghijklmnopqrstuvwxyz") != word.npos &&
            word.find_first_of("aeiouyAEIOUY") != word.npos) {
            if (auto phones = g2p(word, stop); !phones.empty()) {
                unit.phones = std::move(phones);
                unit.source = "g2p";
            }
        }
        pending.push_back({unit.begin, unit.end, phoneme_ids(vocab, unit.phones), unit.source});
        total += pending.back().cost();
    };
    Context context;
    scan(
        text, slices, lexicon, grammar, stop,
        [&](Unit unit) {
            context.push(std::move(unit), append);
            return true;
        },
        overrides, [&] { context.reset(append); });
    context.drain(true, append);
    check_stop(stop);
    if (pending.empty() && resume.byte == 0) throw std::runtime_error("No speakable English text in input");
    while (!pending.empty()) flush();
}
} // namespace kitten
