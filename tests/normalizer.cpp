#include <filesystem>
#include <iostream>
#include <kitten_text_processing/normalizer.hpp>
#include <stdexcept>

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    const std::filesystem::path data(argv[1]);
    for (const auto& entry : std::filesystem::directory_iterator(data)) {
        if (entry.path().filename() != "en") throw std::runtime_error("Expected only the English grammar");
    }
    const auto notices = data.parent_path() / "licenses/kitten_text_processing";
    for (const auto* name : {"LICENSE", "LICENSE-SACREMOSES", "NOTICE"}) {
        if (!std::filesystem::file_size(notices / name)) throw std::runtime_error("Empty license or notice");
    }
    const kitten_text_processing::Normalizer english(data);
    const auto result = english.normalize_text("Pay $12.50 at 5:45 pm for 3.5 kg.");
    if (result != "Pay twelve dollars fifty cents at five forty five PM for three point five kilograms.")
        throw std::runtime_error("Unexpected English normalization: " + result);
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
