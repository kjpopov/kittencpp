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
    constexpr std::string_view amount = "$**999,999,999.99**";
    const auto prices = std::string(amount) + " " + std::string(amount) + " " + std::string(amount);
    size_t price_chunks = 0, prices_seen = 0;
    kitten::encode(prices, lexicon.get(), vocab.get(), [&](const kitten::Tokens& chunk) {
        ++price_chunks;
        for (auto span : chunk.spans) {
            const auto begin = prices_seen++ * (amount.size() + 1);
            if (span.begin_byte != begin || span.end_byte != begin + amount.size() - 2)
                throw std::runtime_error("Lost price range across chunk boundary");
        }
    });
    if (price_chunks < 2 || prices_seen != 3) throw std::runtime_error("Expected three prices across chunks");
#endif
    const auto boundary = std::string(31, 'w') + "&fjlig;ord";
    std::vector<std::string_view> ranges;
    kitten::encode(boundary, lexicon.get(), vocab.get(), [&](const kitten::Tokens& chunk) {
        for (auto span : chunk.spans)
            ranges.push_back(std::string_view(boundary).substr(span.begin_byte, span.end_byte - span.begin_byte));
    });
    if (ranges.size() != 2 || ranges[0] != boundary.substr(0, 31) || ranges[1] != "&fjlig;ord")
        throw std::runtime_error("Split a two-letter entity across source ranges");
    std::string text;
    for (int i = 0; i < 100; ++i) text += "# Hello!\n\n- **World** [link](https://example.org) ✅\n\n";
    text += "| Test | Results |\n|---|---|\n| `foo` | 3.10 |\n\n";
    for (int i = 0; i < 400; ++i) text += "word ";
    text += std::string(128, 'w');
    using kitten::ReadingProfile;
    auto plan = [&](std::string_view input, ReadingProfile profile = ReadingProfile::adaptive) {
        std::vector<size_t> sizes;
        size_t cursor = 0;
        kitten::encode(
            input, lexicon.get(), vocab.get(),
            [&](const kitten::Tokens& chunk) {
                if (chunk.ids.size() > 512 || chunk.spans.empty()) throw std::runtime_error("Invalid chunk");
                sizes.push_back(chunk.spans.size());
                for (auto span : chunk.spans) {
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
    // Four sentences of six words. The short budget fits one sentence, the long one fits three.
    std::string sample;
    for (int i = 0; i < 4; ++i) sample += "Every reader noticed the little boat. ";
    sample.resize(sample.size() - 2);
    if (plan(sample) != std::vector<size_t>{6, 18} ||
        plan(sample, ReadingProfile::interactive) != std::vector<size_t>{6, 6, 6, 6} ||
        plan(sample, ReadingProfile::narration) != std::vector<size_t>{18, 6})
        throw std::runtime_error("Unexpected reading profile boundaries");
    for (auto profile : {ReadingProfile::adaptive, ReadingProfile::interactive, ReadingProfile::narration}) {
        auto sizes = plan(text, profile);
        size_t words = 0;
        for (auto size : sizes) words += size;
        if (words != 708 || sizes.size() < 2 || sizes != plan(text, profile))
            throw std::runtime_error("Missing words or inconsistent plan in long Markdown");
    }
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
