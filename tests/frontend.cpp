#include "frontend.hpp"
#include <algorithm>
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
    const auto grammar = kitten::load_grammar(argv[1]);
    auto encode_tokens = [&](std::string_view text, const kitten::Grammar& selected) {
        std::vector<int64_t> ids;
        kitten::encode(text, lexicon.get(), vocab.get(), selected,
                       [&](const kitten::Tokens& chunk) { ids.insert(ids.end(), chunk.ids.begin(), chunk.ids.end()); });
        return ids;
    };
    auto tokens = [&](std::string_view text) { return encode_tokens(text, grammar); };
    // Verify the actual phoneme tokens, including unchanged or ambiguous readings.
    auto reading = [&](std::string_view text, std::string_view word, std::string_view phones, std::string_view source,
                       const kitten::Overrides& custom = {}) {
        const auto begin = text.find(word);
        const auto expected = kitten::phoneme_ids(vocab.get(), phones);
        for (size_t offset : {size_t{0}, begin + 1}) {
            bool found = false;
            kitten::encode(
                text, lexicon.get(), vocab.get(), grammar,
                [&](const kitten::Tokens& chunk) {
                    for (const auto& span : chunk.spans) {
                        if (span.begin_byte != begin) continue;
                        if (span.end_byte != begin + word.size() || span.source != source ||
                            !std::equal(chunk.ids.data() + span.first, chunk.ids.data() + span.last, expected.begin(),
                                        expected.end()))
                            throw std::runtime_error("Unexpected pronunciation in: " + std::string(text));
                        found = true;
                    }
                },
                kitten::ReadingProfile::interactive, {}, {offset}, custom);
            if (!found) throw std::runtime_error("Missing word: " + std::string(word));
        }
    };
    reading("Ask Dr. Rivera.", "Dr.", "dˈɑktəɹ", "context");
    reading("Ask ‘Dr. Rivera’.", "Dr.", "dˈɑktəɹ", "context");
    reading("Prof. Chen arrived.", "Prof.", "pɹəfˈɛsəɹ", "context");
    reading("[Mr.&nbsp;Smith](url)", "Mr.", "mˈɪstəɹ", "context");
    reading("**Mrs.** Adams", "Mrs.", "mˈɪsᵻz", "context");
    reading("Ms. Évora", "Ms.", "mˈɪz", "context");
    reading("Dr. Lee", "Dr.", "lˈi", "user", {{"dr", {"lˈi", "user"}}});
    if (tokens("Please ask Dr. Rivera and Prof. Chen.") != tokens("Please ask Doctor Rivera and Professor Chen."))
        throw std::runtime_error("Unexpected pause after a title");
    for (auto sample : {"Dr.", "Dr. today", "dr. Lee", "DR. Lee", "Dr.Lee", "Dr. 123", "x_Dr. Lee", "Dr. ×", "Dr. Æ",
                        "Dr. Þ", "Dr. ève", "Dr. "}) {
        const std::string input(sample);
        if (tokens(input) != tokens("`" + input + "`"))
            throw std::runtime_error("Unexpected title expansion: " + input);
    }
    reading("I read a chapter every morning.", "read", "ɹˈid", "context");
    reading("I read every day.", "read", "ɹˈid", "context");
    reading("He read every day.", "read", "ɹˈɛd", "builtin");
    reading("She often read at night.", "read", "ɹˈɛd", "builtin");
    reading("She carefully read a chapter every morning.", "read", "ɹˈɛd", "builtin");
    reading("She will carefully read every page.", "read", "ɹˈid", "context");
    reading("I carefully read a chapter.", "read", "ɹˈɛd", "builtin");
    reading("You’ve read every day.", "read", "ɹˈɛd", "builtin");
    reading("She's read every day.", "read", "ɹˈɛd", "builtin");
    reading("He's read every morning.", "read", "ɹˈɛd", "builtin");
    reading("It's read regularly.", "read", "ɹˈɛd", "builtin");
    reading("It is read regularly.", "read", "ɹˈɛd", "builtin");
    reading("It will be read every day.", "read", "ɹˈɛd", "builtin");
    reading("The papers are often read at night.", "read", "ɹˈɛd", "builtin");
    reading("The book isn’t read every week.", "read", "ɹˈɛd", "builtin");
    reading("We haven't read every day.", "read", "ɹˈɛd", "builtin");
    reading("She can read every day.", "read", "ɹˈid", "context");
    reading("She knows I read every day.", "read", "ɹˈid", "context");
    reading("We often read together.", "read", "ɹˈid", "context");
    reading("I will re**ad** tomorrow.", "re**ad", "ɹˈid", "context");
    reading("I read yesterday.", "read", "ɹˈɛd", "builtin");
    reading("Yesterday I read every page.", "read", "ɹˈɛd", "builtin");
    reading("I have read every book.", "read", "ɹˈɛd", "builtin");
    reading("I read every evening last week.", "read", "ɹˈɛd", "builtin");
    reading("I read. Every day is different.", "read", "ɹˈɛd", "builtin");
    reading("I read [here](every-day).", "read", "ɹˈɛd", "builtin");
    reading("I will `read` every day.", "read", "ɹˈɛd", "builtin");
    reading("I will `---` read.", "read", "ɹˈɛd", "builtin");
    reading("I read `   ` every day.", "read", "ɹˈɛd", "builtin");
    reading("I read `\n` every day.", "read", "ɹˈɛd", "builtin");
    reading("I read every day.", "read", "ɹˈɛd", "user", {{"read", {"ɹˈɛd", "user"}}});
    reading("She will [lead](url) the team tomorrow.", "lead", "lˈid", "context");
    reading("Can lead be recycled?", "lead", "lˈɛd", "builtin");
    reading("Does lead cause illness?", "lead", "lˈɛd", "builtin");
    reading("She can lead the team.", "lead", "lˈid", "context");
    reading("The lead singer.", "lead", "lˈid", "context");
    reading("Exposure to lead paint.", "lead", "lˈɛd", "builtin");
    reading("A cold wind swept across the harbor.", "wind", "wˈɪnd", "context");
    reading("The w&#105;nd is strong.", "w&#105;nd", "wˈɪnd", "context");
    reading("Please wind the clock.", "wind", "wˈInd", "builtin");
    reading("I will\n\nread.", "read", "ɹˈɛd", "builtin");
    reading("I will, read.", "read", "ɹˈɛd", "builtin");
    reading("I will 3 read.", "read", "ɹˈɛd", "builtin");
    reading("[read](url) every day", "read", "ɹˈid", "context");
    reading("She will lead", "lead", "lˈid", "context");
    reading("I read every page.", "read", "ɹˈɛd", "builtin");
    reading("I have read every day.", "read", "ɹˈɛd", "builtin");
    reading("I read a book and jog every day.", "read", "ɹˈɛd", "builtin");
    reading("Every morning I read a chapter.", "read", "ɹˈid", "context");
    reading("I read a short story every night before bed.", "read", "ɹˈid", "context");
    reading("I read the first part of my book every day.", "read", "ɹˈɛd", "builtin");
    reading("What did you read yesterday?", "read", "ɹˈid", "context");
    reading("Read the notes.", "Read", "ɹˈid", "context");
    reading("I read the notes yesterday.", "read", "ɹˈɛd", "builtin");
    reading("We tested for exposure to lead.", "lead", "lˈɛd", "builtin");
    reading("These pipes contain lead.", "lead", "lˈɛd", "builtin");
    reading("Flights were cancelled due to wind.", "wind", "wˈɪnd", "context");
    reading("Roofs exposed to wind and rain.", "wind", "wˈɪnd", "context");
    reading("Illness due to lead contamination.", "lead", "lˈɛd", "builtin");
    reading("Time to wind the clock.", "wind", "wˈInd", "builtin");
    reading("Ready to lead the team.", "lead", "lˈid", "context");
    reading("Wind power is growing.", "Wind", "wˈɪnd", "context");
    reading("The wind blew.", "wind", "wˈɪnd", "context", {{"the", {"ðə", "application"}}});
    reading("The wind blew.", "wind", "wˈInd", "pack:1", {{"wind", {"wˈInd", "pack:1"}}});
    // Slide the phrase through the planner, including a chunk boundary
    // between the ambiguous word and its time cue.
    bool split = false;
    std::string prefix;
    for (int i = 0; i < 40; ++i) {
        const auto passage = prefix + "I read a chapter every morning while we wait for the children to wake up.";
        size_t chunk_number = 0, target = 0;
        kitten::encode(
            passage, lexicon.get(), vocab.get(), grammar,
            [&](const kitten::Tokens& chunk) {
                ++chunk_number;
                for (const auto& span : chunk.spans) {
                    if (span.begin_byte == passage.find("read") && span.source == "context") target = chunk_number;
                    if (span.begin_byte == passage.find("every") && target && target < chunk_number) split = true;
                }
            },
            kitten::ReadingProfile::interactive);
        if (!target) throw std::runtime_error("Lost context near chunk boundary");
        prefix += "blue ";
    }
    if (!split) throw std::runtime_error("Expected a split before the time cue");
    // Avoid predicting skipped words on resume. Case and apostrophes must
    // survive formatting; preserve spelling when no prediction is available.
    std::vector<std::string> attempts, sources;
    const std::string probe = "Django. Pri**yanka**' Jupyter CLI englishonly zxq.";
    kitten::encode(
        probe, lexicon.get(), vocab.get(), grammar,
        [&](const kitten::Tokens& chunk) {
            for (const auto& span : chunk.spans) sources.push_back(span.source);
        },
        kitten::ReadingProfile::interactive, {}, {probe.find("yanka"), kitten::ResumeBoundary::sentence}, {},
        [&](std::string_view word, const std::stop_token&) {
            attempts.emplace_back(word);
            return word == "Priyanka" ? "pɹijˈæŋkə" : "";
        });
    if (attempts != std::vector<std::string>{"Priyanka", "Jupyter"} ||
        sources != std::vector<std::string>{"g2p", "spelling", "spelling", "compound", "spelling"})
        throw std::runtime_error("Unexpected neural fallback or resume behavior");
    // Resume within a formatted word. Every expansion must stay in one span,
    // including the last and first words on either side of each chunk join.
    const kitten::Overrides overrides{{"api", {"ˈA pˈi ˈI", "pack:2"}}, {"one", {"tˈu", "user"}}};
    const auto spoken_api = tokens("ay pee eye");
    std::string repeated = "Skip. ";
    for (int i = 0; i < 40; ++i) repeated += "A**PI** ";
    size_t seen = 0, chunks = 0;
    kitten::encode(
        repeated, lexicon.get(), vocab.get(), grammar,
        [&](const kitten::Tokens& chunk) {
            ++chunks;
            for (const auto& span : chunk.spans) {
                const auto begin = 6 + seen++ * 8;
                if (span.begin_byte != begin || span.end_byte != begin + 5 || span.source != "pack:2" ||
                    !std::equal(chunk.ids.data() + span.first, chunk.ids.data() + span.last, spoken_api.begin() + 1,
                                spoken_api.end() - 3))
                    throw std::runtime_error("Split or mispronounced an override");
            }
        },
        kitten::ReadingProfile::interactive, {}, {9}, overrides);
    if (seen != 40 || chunks < 2) throw std::runtime_error("Lost a dictionary entry at a chunk boundary");
    std::vector<int64_t> numbers;
    kitten::encode(
        "one 1", lexicon.get(), vocab.get(), grammar, [&](const kitten::Tokens& chunk) { numbers = chunk.ids; },
        kitten::ReadingProfile::adaptive, {}, {}, overrides);
    if (numbers != tokens("two one")) throw std::runtime_error("An override changed a generated number");
    if (tokens("englishonly") != tokens("English only") || tokens("65%") != tokens("sixty five percent") ||
        tokens("1.5×") != tokens("one point five times"))
        throw std::runtime_error("Normalization mismatch");
    for (const auto& [written, spoken] : std::initializer_list<std::pair<std::string_view, std::string_view>>{
             {"Play at 1.5x speed.", "Play at one point five times speed."},
             {"2x (normal speed)", "two times (normal speed)"},
             {"2x (3)", "two x three"},
             {"2× (3)", "two times three"},
             {"0.75×,2x!3x?4×", "zero point seven five times, two times! three times? four times"},
             {"‘1.50x’", "‘one point five zero times’"},
             {"[**1.5**&times;](url)…", "one point five times…"}})
        if (tokens(written) != tokens(spoken))
            throw std::runtime_error("Unexpected multiplier: " + std::string(written));
    for (const auto text :
         {"1.5",   "2x3",    "2x 3",   "2x -3", "2x +3",   "2x + 3", "2x - 3", "2x .5", "2x −0.5", "2x − .5", "2 x 3",
          "2x\t3", "1,200x", "12:30x", "2X",    "2xlarge", "2x.txt", "x2x",    "0xFF",  "1.2.3x",  "v2.5x"})
        if (tokens(text) != tokens("`" + std::string(text) + "`"))
            throw std::runtime_error("Unexpected multiplier expansion: " + std::string(text));
    if (tokens("`1.5x`") == tokens("1.5x")) throw std::runtime_error("Expanded multiplier in inline code");
    for (const auto& [written, spoken] : std::initializer_list<std::pair<std::string_view, std::string_view>>{
             {"Install v1.2.3 and restart.", "Install version one point two point three and restart."},
             {"v1.2,v3.4", "version one point two, version three point four"},
             {"v1.2!v3.4", "version one point two! version three point four"},
             {"v1.2?V3.4", "version one point two? version three point four"},
             {"Check v1.2… Then v1.2... Next.", "Check version one point two… Then version one point two... Next."},
             {"V3.12", "version three point twelve"},
             {"v0.1.0.", "version zero point one point zero."},
             {"(v10.02.123)", "(version ten point zero two point one hundred twenty three)"},
             {"[v2&period;**10**.4](url)!", "version two point ten point four!"}})
        if (tokens(written) != tokens(spoken))
            throw std::runtime_error("Unexpected software version: " + std::string(written));
    for (const auto text :
         {"v1", "v1.", "v.2.3", "v1..3", "v1.2.3.4", "v1.2.3-rc1", "v1.2.3+build", "v1.2.3.txt", "v1.2...txt",
          "v1.2beta", "v1.2km", "v1.2%", "libv1.2.3", "v1234567.1", "1.2.3", "127.0.0.1", "3.14"})
        if (tokens(text) != tokens("`" + std::string(text) + "`"))
            throw std::runtime_error("Partial or ambiguous version: " + std::string(text));
    if (tokens("`v1.2.3`") == tokens("v1.2.3")) throw std::runtime_error("Expanded version in inline code");
    constexpr std::string_view longest_version = "v777777.777777.777777";
    const auto updates =
        std::string(longest_version) + " " + std::string(longest_version) + " " + std::string(longest_version);
    size_t versions = 0, version_chunks = 0;
    kitten::encode(updates, lexicon.get(), vocab.get(), grammar, [&](const kitten::Tokens& chunk) {
        ++version_chunks;
        for (const auto& span : chunk.spans) {
            const auto start = versions++ * (longest_version.size() + 1);
            if (chunk.ids.size() > 512 || span.begin_byte != start || span.end_byte != start + longest_version.size())
                throw std::runtime_error("Split a version at a chunk boundary");
        }
    });
    if (versions != 3 || version_chunks < 2) throw std::runtime_error("Expected three versions across chunks");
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
    if (tokens("& hello;") != tokens("and hello;") || tokens("`& hello;`") != tokens("and hello;"))
        throw std::runtime_error("Lost text following a literal ampersand");
    if (tokens("Say &#65; and caf&eacute;.") != tokens("Say A and café.") ||
        tokens("[H&#x45;L**l&#X6F;**](url) can&rsquo;t") != tokens("hello can't") ||
        tokens("6&#53;&period;5&percnt; &AMP; 2&times;3") != tokens("65.5% and 2×3") ||
        tokens("one&nbsp;two&mdash;three&hellip;") != tokens("one two—three…") ||
        tokens("&fjlig;ord &#x1F600; &#0; &#xD800; &#x110000; end") != tokens("fjord end"))
        throw std::runtime_error("Entity pronunciation mismatch");
    if (tokens("`&amp;` \\&amp; &unknown;") != tokens("and amp; and amp; and unknown;") ||
        tokens("&amp;amp;") != tokens("and amp;") ||
        tokens("see https://example.org/a?x=1&amp;y=2 here") != tokens("see here"))
        throw std::runtime_error("Unexpected entity decoding");
#ifdef KITTEN_TEST_GRAMMAR
    const auto am_pm = kitten::load_grammar(argv[1], kitten::HourStyle::am_pm);
    constexpr std::string_view hours[] = {"midnight", "1:00 AM", "2:00 AM", "3:00 AM", "4:00 AM",  "5:00 AM",
                                          "6:00 AM",  "7:00 AM", "8:00 AM", "9:00 AM", "10:00 AM", "11:00 AM",
                                          "noon",     "1:00 PM", "2:00 PM", "3:00 PM", "4:00 PM",  "5:00 PM",
                                          "6:00 PM",  "7:00 PM", "8:00 PM", "9:00 PM", "10:00 PM", "11:00 PM"};
    for (size_t hour = 0; hour < std::size(hours); ++hour) {
        const auto time = (hour < 10 ? "0" : "") + std::to_string(hour) + ":00";
        if (encode_tokens(time, am_pm) != tokens(hours[hour]))
            throw std::runtime_error("Unexpected AM/PM reading: " + time);
    }
    for (const auto sample : {"14:05", "23:59", "07:00 PM", "12:00 am", "17:00:30", "24:00", "17:00Z", "`07:00`"})
        if (encode_tokens(sample, am_pm) != tokens(sample))
            throw std::runtime_error("Hour style changed unrelated input: " + std::string(sample));
    for (const auto& [written, spoken] : std::initializer_list<std::pair<std::string_view, std::string_view>>{
             {"Depart at 14:05.", "Depart at fourteen oh five."},
             {"00:00, 12:00", "midnight, noon"},
             {"00:30", "zero thirty"},
             {"01:00", "oh one hundred"},
             {"[07&#58;09](url)", "seven oh nine"},
             {"12:34", "twelve thirty four"},
             {"17:00", "seventeen hundred"},
             {"23:59!", "twenty three fifty nine!"},
             {"09:00 AM, 12:05&nbsp;pm", "nine ay em, twelve oh five PM"}})
        if (tokens(written) != tokens(spoken))
            throw std::runtime_error("Unexpected clock time: " + std::string(written));
    for (const auto text : {"24:00", "23:60", "9:05", "10:5", "123:45", "09:123", "14:05:30", "25:01:03", "12:00.5",
                            "14:05Z", "T14:05", "2024-02-29T14:05", "13:05 PM", "00:05 am", "14:05:30 pm",
                            "2026-12-31T23:12:15 PM", "13:05  p.m.", "00:05\u00a0AM"})
        if (tokens(text) != tokens("`" + std::string(text) + "`"))
            throw std::runtime_error("Partial or invalid time match: " + std::string(text));
    if (tokens("`14:05`") == tokens("14:05")) throw std::runtime_error("Expanded time inside inline code");
    for (const auto& [written, spoken] : std::initializer_list<std::pair<std::string_view, std::string_view>>{
             {"Meet on 2024-02-29.", "Meet on February twenty ninth twenty twenty four."},
             {"[2000-02-29](url)", "February twenty ninth two thousand"},
             {"(1999-09-09)", "(September ninth nineteen ninety nine)"},
             {"2024-**07**-04", "July fourth twenty twenty four"},
             {"1000-01-01", "January first one thousand"},
             {"2999-12-31", "December thirty first twenty nine ninety nine"}})
        if (tokens(written) != tokens(spoken)) throw std::runtime_error("Unexpected date: " + std::string(written));
    for (const auto text : {"1900-02-29", "2023-02-29", "2024-04-31", "2024-00-01", "2024-13-01", "2024-01-00",
                            "2024-01-32", "0999-12-31", "3000-01-01", "2024-2-9", "02/03/2024", "v2024-02-29",
                            "2024-02-29T12:00", "2024-02-29-1", "2024-02-290", "2024-02-29.1"})
        if (tokens(text) != tokens("`" + std::string(text) + "`"))
            throw std::runtime_error("Partial or invalid date match: " + std::string(text));
    if (tokens("`2024-02-29`") == tokens("2024-02-29")) throw std::runtime_error("Expanded date inside inline code");
    for (const auto& [written, spoken] : std::initializer_list<std::pair<std::string_view, std::string_view>>{
             {"Walk 1.5–2 km.", "Walk one point five to two kilometers."},
             {"Wait 250ms.", "Wait two hundred and fifty milliseconds."},
             {"1 mm, 2cm, 1 m", "one millimeter, two centimeters, one meter"},
             {"0.5–1 mg, 2 g", "zero point five to one milligram, two grams"},
             {"1.0 kg, 1 l, 1 ms", "one point zero kilograms, one liter, one millisecond"},
             {"1-3kg", "one to three kilograms"},
             {"1 L, 2mL, 0 ml", "one liter, two milliliters, zero milliliters"},
             {"1,200 - 1500 m", "one thousand two hundred to one thousand five hundred meters"},
             {"**1.5**&ndash;2&nbsp;km", "one point five to two kilometers"},
             {"2&#160;-&nbsp;3.50 cm", "two to three point five zero centimeters"}})
        if (tokens(written) != tokens(spoken))
            throw std::runtime_error("Unexpected measurement: " + std::string(written));
    for (const auto text : {"v1.2km", "1.5 km/h", "3 gHz", "2 MB", "5 km2", "3 mmHg", "2 cm.5", "01 cm"})
        if (tokens(text) != tokens("`" + std::string(text) + "`"))
            throw std::runtime_error("Partial measurement match: " + std::string(text));
    if (tokens("Pay **$12.50** at [5:45 pm](https://example.org/$99) for 3.5 kg!") !=
            tokens("Pay twelve dollars fifty cents at five forty five PM for three point five kilograms!") ||
        tokens("Café: $**1.01**, &euro;2 and £0.50.") !=
            tokens("Café: one dollar one cent, two euros and fifty pence.") ||
        tokens("**3.5** kg, 1kg and 12:00 PM.") != tokens("three point five kilograms, one kilogram and twelve PM.") ||
        tokens("$0.05; $1,250.00?") != tokens("five cents; one thousand two hundred and fifty dollars?") ||
        tokens("Meet at 01:05AM—£0.01!") != tokens("Meet at one oh five ay em—one penny!"))
        throw std::runtime_error("English phrase pronunciation mismatch");
    if (tokens("Pay&#160;$12.50 and $12.50&nbsp;now.") !=
            tokens("Pay twelve dollars fifty cents and twelve dollars fifty cents now.") ||
        tokens("3.5&nbsp;kg at 5:45&#160;pm") != tokens("three point five kilograms at five forty five PM"))
        throw std::runtime_error("Nonbreaking space interrupted a phrase");
    if (tokens("$5 million, £2.5 million and €1 million") !=
            tokens("five million dollars, two point five million pounds and one million euros") ||
        tokens("$1 billion, £2 billion and €3&nbsp;**billion**") !=
            tokens("one billion dollars, two billion pounds and three billion euros") ||
        tokens("$1,200 million and $1200 million") !=
            tokens("one thousand two hundred million dollars and one thousand two hundred million dollars"))
        throw std::runtime_error("Unexpected currency magnitude");
    if (tokens("`$12.50` $1.234 $2beta 3 kgx 3\nkg") != tokens("12.50 1.234 2beta 3 kgx three kg"))
        throw std::runtime_error("Unexpected English phrase match");
    constexpr std::string_view longest = "777,777,777.777777\u00a0–\u00a0888,888,888.888888\u00a0ms";
    const auto ranges_doc = std::string(longest) + ". " + std::string(longest) + ".";
    size_t ranges_seen = 0;
    kitten::encode(ranges_doc, lexicon.get(), vocab.get(), grammar, [&](const kitten::Tokens& chunk) {
        if (chunk.ids.size() > 512 || chunk.spans.size() != 1 ||
            chunk.spans.front().begin_byte != ranges_seen * (longest.size() + 2) ||
            chunk.spans.front().end_byte != chunk.spans.front().begin_byte + longest.size())
            throw std::runtime_error("Split measurement across chunks");
        ++ranges_seen;
    });
    if (ranges_seen != 2) throw std::runtime_error("Expected two full measurement ranges");
    constexpr std::string_view amount = "$**999,999,999.99**";
    const auto prices = std::string(amount) + " " + std::string(amount) + " " + std::string(amount);
    size_t price_chunks = 0, prices_seen = 0;
    kitten::encode(prices, lexicon.get(), vocab.get(), grammar, [&](const kitten::Tokens& chunk) {
        ++price_chunks;
        for (const auto& span : chunk.spans) {
            const auto begin = prices_seen++ * (amount.size() + 1);
            if (span.begin_byte != begin || span.end_byte != begin + amount.size() - 2)
                throw std::runtime_error("Lost price range across chunk boundary");
        }
    });
    if (price_chunks < 2 || prices_seen != 3) throw std::runtime_error("Expected three prices across chunks");
#endif
    const auto boundary = std::string(31, 'w') + "&fjlig;ord";
    std::vector<std::string_view> ranges;
    kitten::encode(boundary, lexicon.get(), vocab.get(), grammar, [&](const kitten::Tokens& chunk) {
        for (const auto& span : chunk.spans)
            ranges.push_back(std::string_view(boundary).substr(span.begin_byte, span.end_byte - span.begin_byte));
    });
    if (ranges.size() != 2 || ranges[0] != boundary.substr(0, 31) || ranges[1] != "&fjlig;ord")
        throw std::runtime_error("Split a two-letter entity across source ranges");
    std::string text;
    for (int i = 0; i < 100; ++i) text += "# Hello!\n\n- **World** [link](https://example.org) ✅\n\n";
    text += "| Test | Results |\n|---|---|\n| `foo` | 3.10 |\n\n";
    for (int i = 0; i < 400; ++i) text += "word ";
    text += std::string(128, 'w');
    using kitten::ResumeBoundary;
    constexpr std::string_view doc = "# Header\n\nOld news! See [ca**fé**](https://example.org) and caf&eacute;.\n\n"
                                     "```\nignore me\n```\n\nLast line.";
    auto start_at = [&](std::string_view input, kitten::ResumeFrom resume, std::string_view first,
                        std::string_view spoken) {
        std::vector<int64_t> ids;
        size_t begin = input.size();
        kitten::encode(
            input, lexicon.get(), vocab.get(), grammar,
            [&](const kitten::Tokens& chunk) {
                if (ids.empty()) begin = chunk.spans.front().begin_byte;
                ids.insert(ids.end(), chunk.ids.begin(), chunk.ids.end());
            },
            kitten::ReadingProfile::adaptive, {}, resume);
        if (begin != input.find(first) || ids != tokens(spoken))
            throw std::runtime_error("Unexpected reading at byte " + std::to_string(resume.byte));
    };
    const auto accent = doc.find("é") + 1;
    for (const std::string_view factor : {"1.5x", "1.5×", "1.5&times;", "1&period;**5**&#215;"}) {
        const auto sentence = "Café. Play at [" + std::string(factor) + "](url) now.";
        const auto begin = sentence.find(factor);
        for (size_t i = begin; i < begin + factor.size(); ++i)
            start_at(sentence, {i}, factor, "one point five times now.");
        start_at(sentence, {begin + factor.size() - 1, ResumeBoundary::sentence}, "Play",
                 "Play at one point five times now.");
    }
    for (const auto line_break : {"&#10;", "&#13;"}) {
        const auto version = std::string("Install") + line_break + "v1.2 now.";
        start_at(version, {version.find('2')}, "v1.2", "version one point two now.");
        for (const auto speed : {"1.5x", "1.5×"}) {
            const auto sentence = std::string("Play") + line_break + speed + " speed.";
            start_at(sentence, {sentence.find(speed) + 3}, speed, "one point five times speed.");
        }
    }
    start_at("1.5x... Next.", {4}, "Next", "Next.");
    start_at("`1.5×`", {4}, "×", "times");
    start_at("2×3", {1}, "×", "times three");
    start_at("2× 3", {2}, "×", "times three");
    start_at("2x (3)", {1}, "x", "x three");
    start_at("2× (3)", {2}, "×", "times three");
    start_at("2&times; ( [3](url) )", {3}, "&times;", "times three");
    start_at("2x ( -3 )", {1}, "x", "x -3");
    start_at("2x -(3)", {1}, "x", "x -(3)");
    start_at("2x (normal speed)", {1}, "2x", "two times normal speed");
    start_at("2&times;&nbsp;3", {3}, "&times;", "times three");
    start_at("2&times;&#10;3", {3}, "&times;", "times three");
    start_at("2&times;&#13;3", {3}, "&times;", "times three");
    start_at("2x&#13;&#10;+&nbsp;3", {1}, "x", "x plus three");
    start_at("2x [3](url)", {1}, "x", "x three");
    start_at("[2×](url) 3", {2}, "×", "times three");
    start_at("2x [&plus;](url) [&#51;](url)", {1}, "x", "x plus three");
    start_at("2x [speed](3)", {1}, "2x", "two times speed");
    for (const std::string_view text :
         {"1,200x", "1,**200x**", "1,[200x](url)", "[1](url),200x", "1[&comma;](url)200x"}) {
        if (tokens(text) != tokens("1,200x")) throw std::runtime_error("Link changed grouped number pronunciation");
        start_at(text, {text.find('x')}, "x", "x");
    }
    start_at("12:[30x](url)", {6}, "x", "x");
    start_at("[Play](1),[2x](url)", {11}, "2x", "two times");
    start_at("1,\n[2x](url)", {5}, "2x", "two times");
    start_at("2x\n\n[3](url)", {1}, "2x", "two times. three");
    for (const auto pair : {"v1.2,v3.4", "v1.2!v3.4", "v1.2?v3.4"})
        start_at(pair, {8}, "v3.4", "version three point four");
    for (const auto ellipsis : {"v1.2… Next.", "v1.2... Next.", "v1.2&hellip; Next."})
        start_at(ellipsis, {4}, "Next", "Next.");
    constexpr std::string_view release = "Café. Install [v1&period;**12**.3](url) now. Restart.";
    for (size_t i = release.find("v1"); i < release.find(']'); ++i)
        start_at(release, {i}, "v1&period;**12**.3", "version one point twelve point three now. Restart.");
    start_at(release, {release.find("now"), ResumeBoundary::sentence}, "Install",
             "Install version one point twelve point three now. Restart.");
    start_at(release, {release.find("Restart"), ResumeBoundary::sentence}, "Restart", "Restart.");
    constexpr std::string_view title = "Café. Ask [D**r**&period;&nbsp;Lee](url) now.";
    for (size_t i = title.find("D*"); i < title.find("&nbsp;"); ++i) start_at(title, {i}, "D**r", "Doctor Lee now.");
    start_at(title, {title.find("Lee"), ResumeBoundary::sentence}, "Ask", "Ask Doctor Lee now.");
    start_at(title, {title.find("Lee")}, "Lee", "Lee now.");
    constexpr std::string_view quoted = "Ask ‘Dr. Rivera’.";
    start_at(quoted, {quoted.find("Rivera"), ResumeBoundary::sentence}, "Ask", "Ask Doctor Rivera.");
    start_at("Old Dr.\n\nLee", {9, ResumeBoundary::sentence}, "Lee", "Lee");
    start_at("Old `Dr. Lee`", {9, ResumeBoundary::sentence}, "Lee", "Lee");
    start_at(doc, {accent}, "ca**fé", "cafe and cafe. Last line.");
    start_at(doc, {doc.find("**")}, "ca**fé", "cafe and cafe. Last line.");
    start_at(doc, {doc.find("acute")}, "caf&", "cafe. Last line.");
    start_at(doc, {doc.find("example")}, "and", "and cafe. Last line.");
    start_at(doc, {doc.find("ignore"), ResumeBoundary::paragraph}, "Last", "Last line.");
    start_at(doc, {accent, ResumeBoundary::sentence}, "See", "See cafe and cafe. Last line.");
    start_at(doc, {accent, ResumeBoundary::paragraph}, "Old", "Old news! See cafe and cafe. Last line.");
    start_at("One\nsoft break.", {6, ResumeBoundary::paragraph}, "One", "One soft break.");
    start_at("One  \nhard break.", {7, ResumeBoundary::paragraph}, "One", "One. Hard break.");
    start_at("One  \nhard break.", {7, ResumeBoundary::sentence}, "hard", "Hard break.");
    start_at("- Old item\n- New item", {16, ResumeBoundary::paragraph}, "New", "New item");
    start_at("One. Two, three? Four!", {4, ResumeBoundary::sentence}, "Two", "Two, three? Four!");
    start_at("One. Two, three? Four!", {10, ResumeBoundary::sentence}, "Two", "Two, three? Four!");
#ifdef KITTEN_TEST_GRAMMAR
    constexpr std::string_view train = "Café. Depart at [14&#58;**05**](url) today.";
    for (size_t i = train.find("14"); i < train.find("**]"); ++i)
        start_at(train, {i}, "14&#58;**05", "fourteen oh five today.");
    start_at(train, {train.find("05"), ResumeBoundary::sentence}, "Depart", "Depart at fourteen oh five today.");
    constexpr std::string_view date = "Café. Meet on [2024-**02**&#45;29](url) at noon.";
    for (size_t i = date.find("2024"); i < date.find(']'); ++i)
        start_at(date, {i}, "2024-**02**&#45;29", "February twenty ninth twenty twenty four at noon.");
    start_at(date, {date.find("29"), ResumeBoundary::sentence}, "Meet",
             "Meet on February twenty ninth twenty twenty four at noon.");
    constexpr std::string_view price = "Earlier. Pay [**$12.50**](url) now.";
    for (size_t i = price.find('$'); i < price.find("**]"); ++i)
        start_at(price, {i}, "$12.50", "twelve dollars fifty cents now.");
    start_at(price, {price.find("50"), ResumeBoundary::sentence}, "Pay", "Pay twelve dollars fifty cents now.");
    constexpr std::string_view distance = "Café. Walk [**1.5**&ndash;2&nbsp;km](url) today.";
    for (size_t i = distance.find('1'); i < distance.find(']'); ++i)
        start_at(distance, {i}, "1.5**&ndash;2&nbsp;km", "one point five to two kilometers today.");
    start_at(distance, {distance.find("km"), ResumeBoundary::sentence}, "Walk",
             "Walk one point five to two kilometers today.");
#endif
    // A selected sentence can begin many chunks before the requested byte.
    const auto long_doc = "Earlier. " + text.substr(text.find("word ")) + " Next. Last.";
    start_at(long_doc, {long_doc.find("Next"), ResumeBoundary::sentence}, "word", long_doc.substr(9));
    start_at(long_doc, {long_doc.find("Next")}, "Next", "Next. Last.");
    using kitten::ReadingProfile;
    auto plan = [&](std::string_view input, ReadingProfile profile = ReadingProfile::adaptive) {
        std::vector<size_t> sizes;
        size_t cursor = 0;
        kitten::encode(
            input, lexicon.get(), vocab.get(), grammar,
            [&](const kitten::Tokens& chunk) {
                if (chunk.ids.size() > 512 || chunk.spans.empty()) throw std::runtime_error("Invalid chunk");
                sizes.push_back(chunk.spans.size());
                for (const auto& span : chunk.spans) {
                    if (span.begin_byte < cursor || span.end_byte > input.size() || span.begin_byte >= span.end_byte ||
                        span.first >= span.last || span.last > chunk.ids.size() - 2)
                        throw std::runtime_error("Invalid source range");
                    cursor = span.end_byte;
                }
            },
            profile);
        if (cursor != input.size()) throw std::runtime_error("Missing final word");
        return sizes;
    };
    const auto ending = "The committee agreed to proceed without further delay. Every reader noticed";
    if (plan(ending) != std::vector<size_t>{11} || plan(ending, ReadingProfile::interactive) != std::vector<size_t>{11})
        throw std::runtime_error("Isolated a short closing sentence");
    // Each 'word' costs six tokens including the separator. All three breaks fit the short budget.
    auto words = [](size_t count) {
        std::string result = "word";
        for (size_t i = 1; i < count; ++i) result += " word";
        return result;
    };
    for (auto separator : {", ", "; ", ": ", " — "}) {
        if (plan(words(10) + separator + words(12)) != std::vector<size_t>{10, 12})
            throw std::runtime_error("Missed clause boundary");
    }
    if (plan(words(7) + "!\n\n" + words(4) + ". " + words(3) + ", " + words(10)).front() != 7 ||
        plan(words(7) + ". " + words(4) + "\n\n" + words(3) + ", " + words(10)).front() != 11 ||
        plan(words(7) + ". " + words(6) + ", " + words(10)).front() != 7)
        throw std::runtime_error("Unexpected boundary priority");
    const auto unbroken = plan(words(18));
    if (unbroken.size() != 2 || unbroken.back() < 4 || unbroken.front() + unbroken.back() != 18)
        throw std::runtime_error("Unbalanced word fallback");
    if (plan("Yes, " + words(22)).front() == 1) throw std::runtime_error("Isolated a short introduction");
    // The last six words are too short for a separate narration chunk.
    std::string sample;
    for (int i = 0; i < 4; ++i) sample += "Every reader noticed the little boat. ";
    sample.resize(sample.size() - 2);
    if (plan(sample) != std::vector<size_t>{6, 18} ||
        plan(sample, ReadingProfile::interactive) != std::vector<size_t>{6, 6, 6, 6} ||
        plan(sample, ReadingProfile::narration) != std::vector<size_t>{24})
        throw std::runtime_error("Unexpected reading profile boundaries");
    for (auto profile : {ReadingProfile::adaptive, ReadingProfile::interactive, ReadingProfile::narration}) {
        auto sizes = plan(text, profile);
        size_t count = 0;
        for (auto size : sizes) count += size;
        if (count != 708 || sizes.size() < 2 || sizes != plan(text, profile))
            throw std::runtime_error("Missing words or inconsistent plan in long Markdown");
    }
    // Exercise the hard limit with a synthetic pronunciation, punctuation and both end tokens.
    json_object_object_add(lexicon.get(), "longest", json_object_new_string(std::string(508, 'a').c_str()));
    std::vector<size_t> lengths;
    kitten::encode("Go. Longest! Go.", lexicon.get(), vocab.get(), grammar,
                   [&](const kitten::Tokens& chunk) { lengths.push_back(chunk.ids.size()); });
    if (lengths.size() != 3 || lengths[1] != 512) throw std::runtime_error("Incorrect token limit accounting");
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
