#include "assets.hpp"
#include "kitten.hpp"
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <unistd.h>

namespace {
std::string read_text(std::istream& input) {
    std::string text(kitten::max_input_bytes + 1, '\0');
    input.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (input.bad() || (input.fail() && !input.eof())) throw std::runtime_error("Cannot read input");
    text.resize(input.gcount());
    if (text.size() > kitten::max_input_bytes) throw std::runtime_error("Input exceeds 1 MiB");
    return text;
}

// Publish the WAV only after a successful final header update.
class Wave {
    std::string temp;
    struct CloseFile {
        void operator()(FILE* file) const noexcept { std::fclose(file); }
    };
    std::unique_ptr<FILE, CloseFile> out;
    uint32_t bytes = 0;

public:
    explicit Wave(const std::string& path) : temp(path + ".XXXXXX") {
        int fd = mkstemp(temp.data());
        if (fd < 0) throw std::runtime_error("Cannot create WAV beside " + path);
        out.reset(fdopen(fd, "wb"));
        if (!out) {
            close(fd);
            std::remove(temp.c_str());
            throw std::runtime_error("Cannot open WAV");
        }
    }
    ~Wave() {
        if (!temp.empty()) std::remove(temp.c_str());
    }
    void append(const std::vector<float>& samples) {
        if (samples.size() > (UINT32_MAX - 36 - bytes) / 2)
            throw std::runtime_error("WAV exceeds 4 GiB; split the document");
        if (!bytes && std::fseek(out.get(), 44, SEEK_SET)) throw std::runtime_error("Cannot reserve WAV header");
        std::vector<int16_t> pcm;
        pcm.reserve(samples.size());
        for (float sample : samples) pcm.push_back(static_cast<int16_t>(std::lround(sample * 32767.f)));
        if (std::fwrite(pcm.data(), 2, pcm.size(), out.get()) != pcm.size())
            throw std::runtime_error("Cannot write WAV");
        bytes += pcm.size() * 2;
    }
    void finish(const char* path) {
        if (std::fseek(out.get(), 0, SEEK_SET)) throw std::runtime_error("Cannot seek WAV");
        auto write = [&](uint32_t value, unsigned count = 4) {
            if (std::fwrite(&value, count, 1, out.get()) != 1) throw std::runtime_error("Cannot write WAV header");
        };
        // The voice pack and PCM writer both require a little-endian host.
        std::fputs("RIFF", out.get());
        write(36 + bytes);
        std::fputs("WAVEfmt ", out.get());
        write(16);
        write(1, 2);
        write(1, 2);
        write(kitten::sample_rate);
        write(2 * kitten::sample_rate);
        write(2, 2);
        write(16, 2);
        std::fputs("data", out.get());
        write(bytes);
        if (std::ferror(out.get()) || std::fclose(out.release()) || std::rename(temp.c_str(), path))
            throw std::runtime_error("Cannot finalize WAV");
        temp.clear();
    }
};
} // namespace

int main(int argc, char** argv) try {
    auto usage = [] {
        std::cerr << "Usage: kittencpp MODEL_DIR|@mini[:/absolute/path] VOICE OUTPUT.wav [--profile "
                     "adaptive|interactive|narration] [--hour-style hundreds|am-pm] "
                     "[--no-g2p | --g2p-model FILE] [--application-dictionary FILE] [--dictionary FILE] [--pack "
                     "FILE]... [--sources] "
                     "('Text to speak.' | --file INPUT.md | -)\n";
        return 2;
    };
    int input = 4;
    auto profile = kitten::ReadingProfile::adaptive;
    bool profile_selected = false;
    std::optional<kitten::HourStyle> hour_style;
    kitten::Dictionaries dictionaries;
    bool sources = false;
    while (input < argc) {
        const std::string_view option(argv[input]);
        if (option == "--no-g2p" || option == "--g2p-model") {
            auto& model = dictionaries.g2p_model;
            if (!model || !model->empty()) return usage();
            if (option == "--no-g2p")
                model.reset();
            else {
                if (argc < input + 3 || !*argv[input + 1]) return usage();
                model = argv[++input];
            }
            ++input;
            continue;
        }
        if (option == "--sources") {
            if (sources) return usage();
            sources = true;
            ++input;
            continue;
        }
        if (option != "--profile" && option != "--hour-style" && option != "--dictionary" &&
            option != "--application-dictionary" && option != "--pack")
            break;
        if (argc < input + 3) return usage();
        const std::string_view value(argv[input + 1]);
        if (value.empty()) return usage();
        if (option == "--hour-style") {
            if (hour_style) return usage();
            if (value == "am-pm")
                hour_style = kitten::HourStyle::am_pm;
            else if (value == "hundreds")
                hour_style = kitten::HourStyle::hundreds;
            else
                return usage();
        } else if (option == "--pack") {
            dictionaries.packs.emplace_back(value);
        } else if (option != "--profile") {
            auto& dictionary = option == "--dictionary" ? dictionaries.user : dictionaries.application;
            if (!dictionary.empty()) return usage();
            dictionary = value;
        } else {
            if (profile_selected) return usage();
            profile_selected = true;
            if (value == "interactive")
                profile = kitten::ReadingProfile::interactive;
            else if (value == "narration")
                profile = kitten::ReadingProfile::narration;
            else if (value != "adaptive")
                return usage();
        }
        input += 2;
    }
    if (argc <= input) return usage();
    const std::string_view arg(argv[input]);
    const bool file = arg == "--file";
    if (argc != input + (file ? 2 : 1)) return usage();
    // A closed pipe must unwind Wave normally, so its temporary file is removed.
    if (std::signal(SIGPIPE, SIG_IGN) == SIG_ERR) throw std::runtime_error("Cannot configure output streams");
    // mkstemp can otherwise reuse a closed standard descriptor for the WAV.
    if (fcntl(STDOUT_FILENO, F_GETFD) < 0) throw std::runtime_error("Cannot write timings to stdout");
    if (fcntl(STDERR_FILENO, F_GETFD) < 0 && !std::freopen("/dev/null", "w", stderr)) return 1;
    std::string text;
    if (file && std::string_view(argv[input + 1]) != "-") {
        const auto* path = argv[input + 1];
        if (std::filesystem::exists(argv[3]) && std::filesystem::equivalent(argv[3], path))
            throw std::runtime_error("Choose a different WAV path from the input document");
        std::ifstream in(path, std::ios::binary);
        if (!in) throw std::runtime_error("Cannot open input document: " + std::string(path));
        text = read_text(in);
    } else if (file || arg == "-")
        text = read_text(std::cin);
    else
        text = arg;
    if (std::filesystem::exists(argv[3])) {
        auto check_path = [&](const std::filesystem::path& path) {
            if (!path.empty() && std::filesystem::exists(path) && std::filesystem::equivalent(argv[3], path))
                throw std::runtime_error("Choose a different WAV path from the pronunciation file");
        };
        kitten::check_asset_output(argv[1], argv[3]);
        if (dictionaries.g2p_model) check_path(*dictionaries.g2p_model);
        check_path(dictionaries.application);
        check_path(dictionaries.user);
        for (const auto& path : dictionaries.packs) check_path(path);
    }
    Wave wav(argv[3]);
    using clock = std::chrono::steady_clock;
    auto start = clock::now();
    auto engine =
        kitten::Engine::with_dictionaries(argv[1], dictionaries, hour_style.value_or(kitten::HourStyle::hundreds));
    auto ready = clock::now();
    size_t samples = 0, chunks = 0;
    engine.stream(
        text, argv[2], 1.f,
        [&](kitten::Speech&& speech) {
            wav.append(speech.samples);
            if (!chunks++)
                std::cout << "word\tbegin_byte\tend_byte\tbegin_sample\tend_sample" << (sources ? "\tsource\n" : "\n");
            for (const auto& word : speech.words) {
                std::cout << word.text << '\t' << word.begin_byte << '\t' << word.end_byte << '\t'
                          << samples + word.begin_sample << '\t' << samples + word.end_sample;
                if (sources) std::cout << '\t' << word.source;
                std::cout << '\n';
            }
            if (!std::cout.flush() || std::ferror(stdout)) throw std::runtime_error("Cannot write timings to stdout");
            samples += speech.samples.size();
            std::cerr << "Chunks: " << chunks << ", audio: " << double(samples) / kitten::sample_rate << " s\n";
        },
        profile);
    wav.finish(argv[3]);
    auto done = clock::now();
    std::cerr << "Load: " << std::chrono::duration<double>(ready - start).count()
              << " s, synthesis: " << std::chrono::duration<double>(done - ready).count() << " s\n";
} catch (const std::exception& error) {
    std::cerr << "kittencpp: " << error.what() << '\n';
    return 1;
}
