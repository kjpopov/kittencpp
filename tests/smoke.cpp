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
    kitten::Engine engine(argv[1], {}); // Empty optional dictionary remains unambiguous.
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
        require(result.words.front().source == "builtin", "Missing pronunciation source in assembled speech");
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
    constexpr std::string_view update = "Café. Install [v1.**12**.3](url) now.";
    const auto release = engine.speak(update, "otis", 1.f, kitten::ReadingProfile::adaptive, {}, {update.find("12")});
    require(release.words.size() == 2 && release.words[0].text == "v1.**12**.3" &&
                release.words[0].source == "generated" && release.words[0].begin_byte == update.find("v1") &&
                release.words[0].end_byte == update.find(']') &&
                release.words[0].begin_sample < release.words[0].end_sample &&
                release.words[0].end_sample <= release.words[1].begin_sample && release.words[1].text == "now",
            "Unexpected version selection");
    constexpr std::string_view playback = "Café. Listen at [**1.5**&times;](url) speed.";
    const auto rate =
        engine.speak(playback, "otis", 1.f, kitten::ReadingProfile::adaptive, {}, {playback.find("times")});
    require(rate.words.size() == 2 && rate.words[0].text == "1.5**&times;" && rate.words[0].source == "generated" &&
                rate.words[0].begin_byte == playback.find("1.5") && rate.words[0].end_byte == playback.find(']') &&
                rate.words[0].begin_sample < rate.words[0].end_sample &&
                rate.words[0].end_sample <= rate.words[1].begin_sample && rate.words[1].text == "speed",
            "Unexpected multiplier selection");
    constexpr std::string_view title = "Earlier. Ask **Dr.** Rivera.";
    const auto doctor = engine.speak(title, "otis", 1.f, kitten::ReadingProfile::adaptive, {}, {title.find(".**")});
    require(doctor.words.size() == 2 && doctor.words[0].text == "Dr." && doctor.words[0].source == "context" &&
                doctor.words[0].begin_byte == title.find("Dr.") && doctor.words[0].end_byte == title.find(".**") + 1 &&
                doctor.words[0].begin_sample < doctor.words[0].end_sample &&
                doctor.words[0].end_sample <= doctor.words[1].begin_sample && doctor.words[1].text == "Rivera",
            "Unexpected title selection");
    std::string article =
        "# Englishonly — ca**fé** ✅\n\n[Hel**lo**](https://example.org) **world** `abcxyzzy` 65%\n\n"
        "```cpp\nignored\n```\n\nIt’s nice. &#65; caf&eacute; &amp; 6&#53;&period;5&percnt; `& hello;`\n";
    std::vector<std::string> expected{"Englishonly", "ca**fé",      "Hel**lo", "world",
                                      "abcxyzzy",    "65%",         "It’s",    "nice",
                                      "&#65;",       "caf&eacute;", "&amp;",   "6&#53;&period;5&percnt;",
                                      "&",           "hello"};
#ifdef KITTEN_TEST_GRAMMAR
    article += "\n**$12.50**, [5:45 pm](https://example.org/$80) for 3.5 kg. &#36;1&period;01. €3&nbsp;billion.\n";
    expected.insert(expected.end(), {"$12.50", "5:45 pm", "for", "3.5 kg", "&#36;1&period;01", "€3&nbsp;billion"});
    // Use a single chunk here. Leading silence trimmed at later joins can vary between recordings.
    constexpr std::string_view measures = "Walk [**1.5**–2&nbsp;km](url). Wait 250ms.";
    const auto walk = engine.speak(measures, "eleanor", 1.f, kitten::ReadingProfile::narration);
    require(walk.words.size() == 4 && walk.words[1].text == "1.5**–2&nbsp;km" && walk.words[3].text == "250ms",
            "Unexpected measurement ranges");
    size_t measured = 0;
    engine.stream(
        measures, "eleanor", 1.f,
        [&](kitten::Speech&& chunk) {
            require(chunk.samples.size() == walk.samples.size(), "Unexpected measurement audio length");
            for (const auto& w : chunk.words) {
                const auto& word = walk.words.at(measured++);
                require(w.begin_byte == word.begin_byte && w.end_byte == word.end_byte &&
                            w.begin_sample == word.begin_sample && w.end_sample == word.end_sample &&
                            w.begin_sample < w.end_sample && w.end_sample <= chunk.samples.size(),
                        "Measurement timing mismatch");
            }
        },
        kitten::ReadingProfile::narration);
    require(measured == walk.words.size(), "Missing streamed measurement");
    constexpr std::string_view meeting = "Café. Meet on [2024-**02**-29](url) at noon.";
    const auto date = engine.speak(meeting, "eleanor", 1.f, kitten::ReadingProfile::adaptive, {}, {meeting.find("29")});
    require(date.words.size() == 3 && date.words[0].text == "2024-**02**-29" && date.words[0].source == "generated" &&
                date.words[0].begin_byte == meeting.find("2024") && date.words[0].end_byte == meeting.find(']') &&
                date.words[0].begin_sample < date.words[0].end_sample &&
                date.words[0].end_sample <= date.words[1].begin_sample,
            "Unexpected date selection");
    constexpr std::string_view train = "Café. Depart at [14:**05**](url) today.";
    const auto departure = engine.speak(train, "otis", 1.f, kitten::ReadingProfile::adaptive, {}, {train.find("05")});
    require(departure.words.size() == 2 && departure.words[0].text == "14:**05" &&
                departure.words[0].source == "generated" && departure.words[0].begin_byte == train.find("14") &&
                departure.words[0].end_byte == train.find("**]") &&
                departure.words[0].begin_sample < departure.words[0].end_sample &&
                departure.words[0].end_sample <= departure.words[1].begin_sample,
            "Unexpected clock time selection");
#endif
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
    size_t chunks = 0, samples = 0, words = 0;
    engine.stream(document, "eleanor", 1.f, [&](kitten::Speech&& chunk) {
        require(!chunk.words.empty(), "Empty stream chunk");
        for (const auto& word : chunk.words) {
            require(words < spoken.words.size(), "Extra word in stream");
            const auto& full = spoken.words[words++];
            require(word.text == full.text && word.begin_byte == full.begin_byte && word.end_byte == full.end_byte,
                    "Stream source range differs from speak");
            require(word.end_sample <= chunk.samples.size() && samples + word.begin_sample == full.begin_sample &&
                        samples + word.end_sample == full.end_sample,
                    "Stream timing differs from speak");
        }
        samples += chunk.samples.size();
        ++chunks;
    });
    require(chunks >= 2, "Expected multiple stream chunks");
    require(words == spoken.words.size() && samples == spoken.samples.size(), "Stream length differs from speak");
    // A resumed recording uses original byte ranges and a fresh sample clock.
    const std::string prefix = "Old text.\n\n```\nskip me\n```\n\n";
    const auto resumed = prefix + article + article;
    const kitten::ResumeFrom resume{resumed.find("skip"), kitten::ResumeBoundary::paragraph};
    auto tail = engine.speak(resumed, "eleanor", 1.f, kitten::ReadingProfile::adaptive, {}, resume);
    require(tail.words.size() == 2 * expected.size(), "Unexpected resumed length");
    size_t previous_end = 0;
    for (size_t i = 0; i < tail.words.size(); ++i) {
        const auto& w = tail.words[i];
        require(w.begin_byte == prefix.size() + spoken.words[i].begin_byte &&
                    w.end_byte == prefix.size() + spoken.words[i].end_byte && w.text == spoken.words[i].text,
                "Resumed highlight moved");
        require(previous_end <= w.begin_sample && w.begin_sample < w.end_sample && w.end_sample <= tail.samples.size(),
                "Invalid resumed timing");
        previous_end = w.end_sample;
    }
    size_t resumed_words = 0, resumed_chunks = 0;
    engine.stream(
        resumed, "eleanor", 1.f,
        [&](kitten::Speech&& chunk) {
            ++resumed_chunks;
            for (const auto& w : chunk.words) {
                const auto& full = tail.words.at(resumed_words++);
                require(w.begin_byte == full.begin_byte && w.end_byte == full.end_byte && w.text == full.text &&
                            w.begin_sample < w.end_sample && w.end_sample <= chunk.samples.size(),
                        "Invalid resumed stream");
            }
        },
        kitten::ReadingProfile::adaptive, {}, resume);
    require(resumed_chunks >= 2 && resumed_words == tail.words.size(), "Missing resumed chunks");
    for (const auto offset : {document.size() - 1, document.size()}) {
        auto done = engine.speak(document, "eleanor", 1.f, kitten::ReadingProfile::interactive, {}, {offset});
        require(done.words.empty() && done.samples.empty(), "Unexpected speech after final word");
    }
    bool rejected = false;
    try {
        engine.speak(text, "eleanor", 1.f, kitten::ReadingProfile::adaptive, {}, {text.size() + 1});
    } catch (const std::out_of_range&) {
        rejected = true;
    }
    require(rejected, "Accepted offset past end of document");
    // Otis starts the vowel in "Every" well inside the model's padding token.
    const std::string joined =
        "The committee reviewed the annual budget and decided that several important projects would continue "
        "through the coming winter season without further delay. Every reader noticed the change before the meeting "
        "was over.";
    size_t parts = 0;
    engine.stream(
        joined, "otis", 1.f,
        [&](kitten::Speech&& chunk) {
            if (++parts != 2) return;
            require(!chunk.words.empty() && chunk.words.front().text == "Every", "Unexpected join position");
            const auto onset =
                std::ranges::find_if(chunk.samples, [](float x) { return std::abs(x) >= .00316227766f; });
            require(onset != chunk.samples.end(), "Silent second chunk");
            const auto active = static_cast<size_t>(onset - chunk.samples.begin());
            constexpr size_t frame = kitten::sample_rate / 40;
            require(active >= frame && active < 2 * frame, "Expected 25 to 50 ms of lead-in before Every");
            const auto& every = chunk.words.front();
            require(every.begin_sample <= active && active < every.begin_sample + frame && active < every.end_sample,
                    "Highlight misses the start of Every");
        },
        kitten::ReadingProfile::narration);
    require(parts == 2, "Expected one join");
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
