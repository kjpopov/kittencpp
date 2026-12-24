#include "frontend.hpp"
#include <iostream>
#include <onnxruntime_cxx_api.h>
#include <stdexcept>

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "test"};
    auto predict = kitten::load_g2p(env, argv[1], std::filesystem::path{});
    if (!predict) throw std::runtime_error("Missing English G2P model");
    // Golden predictions from Mini's original English checkpoint, including
    // case-sensitive input, secondary stress and the tap in Jupyter.
    const std::pair<std::string_view, std::string_view> examples[]{
        {"Priyanka", "pɹijˈæŋkə"}, {"Jupyter", "ʤˈupiTəɹ"}, {"Saoirse", "sˈWˌɜɹs"}, {"Kubernetes", "kˌubəɹnˈits"},
        {"Tenzin", "tˈɛntsən"},    {"Django", "ʤˈɑŋɡO"},    {"Aurelia", "ɔɹˈiljə"}, {"Postgres", "pˈOstɡəɹz"}};
    for (const auto& [word, expected] : examples) {
        if (predict(word, {}) != expected || predict(word, {}) != expected)
            throw std::runtime_error("Unexpected pronunciation: " + std::string(word));
    }
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
