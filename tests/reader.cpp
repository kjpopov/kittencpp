#include "playback.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Simulate an audio sink which consumes one complete model frame at a time.
std::vector<kitten::Word> play(reader::Playback& player) {
    std::vector<kitten::Word> heard;
    while (!player.done()) {
        auto samples = player.pending(0);
        if (samples.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        if (auto word = player.highlight(); word && (heard.empty() || word->begin_byte != heard.back().begin_byte))
            heard.push_back(*word);
        player.advance(std::min<std::size_t>(600, samples.size()));
    }
    check(!player.highlight(), "Stale highlight at end");
    return heard;
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "Pass model directory");
    kitten::Engine engine(argv[1]);
    const std::string intro = "The children sat beside the river and watched the birds fly over the trees. ";
    const std::string text =
        intro + intro + intro + intro + intro + intro + "\n\n🍏 Café. Pay [**$12.50**](url) now.\n\n" + intro;
    reader::Playback player(engine, text);
    check(!player.seek(0), "Unexpected initial cache hit");
    while (player.pending(0).empty()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    check(!player.seek(text.find("Café")), "Distant click should supersede pending synthesis");
    auto words = play(player);
    check(!words.empty() && words.front().text == "Café" && words.back().text == "trees", "Stale or missing audio");
    for (std::size_t i = 1; i < words.size(); ++i)
        check(words[i - 1].end_byte <= words[i].begin_byte, "Duplicate or reordered words");
    check(player.seek(text.find("50")), "Expected a cached price");
    auto price = player.highlight();
    if (!price) throw std::runtime_error("Missing highlight");
#ifdef KITTEN_TEST_GRAMMAR
    check(price->text == "$12.50", "Click skipped the start of the amount");
#endif
    auto cached = player.pending(0);
    check(!cached.empty() && player.pending(1).data() == cached.data() + 1, "Incorrect device queue offset");
    check(player.seek(text.find("now")), "Forward seek failed");
    auto now = player.highlight();
    check(now && now->text == "now", "Forward highlight failed");
    player.stop();
    check(player.seek(text.find("50")) && player.pending(0).data() == cached.data(), "Replay regenerated audio");
    player.advance(price->end_sample - price->begin_sample);
    auto next = player.highlight();
    check(!next || next->begin_byte != price->begin_byte, "Highlight extended past end sample");
    check(player.seek(text.find("Café")), "Cached start missing");
    check(!player.highlight(), "Cached start should retain initial silence");
    check(play(player).size() == words.size(), "Missing words during replay");
    check(!player.seek(text.size()) && play(player).empty(), "End click replayed stale audio");
    // Stop before the worker can finish the whole document. A cache hit
    // must also restart synthesis for the remainder of the document.
    reader::Playback paused(engine, intro + intro + intro + intro);
    paused.seek(0);
    while (paused.pending(0).empty()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    paused.stop();
    check(paused.seek(0), "Missing cache after stop");
    auto resumed = play(paused);
    check(!resumed.empty() && resumed.back().end_byte == 4 * intro.size() - 2, "Stopped stream never resumed");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
