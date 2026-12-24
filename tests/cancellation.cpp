#include "kitten.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
constexpr auto profile = kitten::ReadingProfile::narration;

template <class F> void expect_cancelled(F operation) {
    try {
        operation();
    } catch (const kitten::Cancelled&) {
        return;
    }
    throw std::runtime_error("Expected cancellation");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("Pass model directory");
    kitten::Engine engine(argv[1]);
    const std::string sentence = "The morning train crossed the river and continued through the quiet valley. ";
    std::string document;
    for (int i = 0; i < 8; ++i) document += sentence;

    std::stop_source stopped;
    stopped.request_stop();
    auto unexpected = [](kitten::Speech&&) { throw std::runtime_error("Unexpected callback"); };
    expect_cancelled([&] { engine.stream(document, "eleanor", 1.f, unexpected, profile, stopped.get_token()); });
    expect_cancelled([&] { engine.speak(document, "eleanor", 1.f, profile, stopped.get_token()); });

    // Stop on the final chunk from the callback itself, or from a controller
    // thread while the first callback of a longer reading is still active.
    for (const auto& text : {std::string("Hello"), document}) {
        std::stop_source source;
        size_t calls = 0;
        expect_cancelled([&] {
            engine.stream(
                text, "eleanor", 1.f,
                [&](kitten::Speech&& chunk) {
                    ++calls;
                    if (chunk.samples.empty() || chunk.words.empty() ||
                        (text == document && chunk.words.back().end_byte >= document.size() - sentence.size()))
                        throw std::runtime_error("Unexpected first chunk");
                    if (text == document) {
                        std::jthread controller([&] { source.request_stop(); });
                        controller.join();
                    } else {
                        source.request_stop();
                    }
                },
                profile, source.get_token());
        });
        if (calls != 1) throw std::runtime_error("Expected one callback");
    }

    // Measure a stop during synthesis. A late controller can miss the entire
    // reading, so neither early callbacks nor normal completion are failures.
    for (bool streaming : {true, false}) {
        std::stop_source source;
        Clock::time_point requested;
        std::jthread controller([&] {
            std::this_thread::sleep_for(50ms);
            requested = Clock::now();
            source.request_stop();
        });
        try {
            if (streaming)
                engine.stream(document, "eleanor", 1.f, [](kitten::Speech&&) {}, profile, source.get_token());
            else
                engine.speak(document, "eleanor", 1.f, profile, source.get_token());
        } catch (const kitten::Cancelled&) {
            const auto finished = Clock::now();
            controller.join();
            std::cout << (streaming ? "stream" : "speak")
                      << " stop latency: " << std::chrono::duration<double, std::milli>(finished - requested).count()
                      << " ms\n";
            continue;
        }
        std::cout << (streaming ? "stream" : "speak") << " completed before observing cancellation\n";
    }

    std::stop_source fresh;
    const auto result = engine.speak("Hello again.", "eleanor", 1.f, profile, fresh.get_token());
    if (result.samples.empty() || result.words.size() != 2 || result.words.back().text != "again")
        throw std::runtime_error("Engine failed after cancellation");
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
