#include "kitten.hpp"
#include "assets.hpp"
#include "frontend.hpp"
#include <json-c/json.h>
#include <onnxruntime_cxx_api.h>
#include <zip.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#if defined(__APPLE__) && defined(__aarch64__)
#include <sys/sysctl.h>
#endif

namespace kitten {
namespace {
using namespace std::literals;
using std::runtime_error;
using Json = std::unique_ptr<json_object, decltype(&json_object_put)>;
using Archive = std::unique_ptr<zip_t, decltype(&zip_discard)>;
using Voice = std::array<float, 256>;
constexpr size_t samples_per_frame = 600;

// On Apple Silicon the fastest core cluster can have more than four cores.
// Limit the pool to the measured latency benefit and keep the existing fallback.
constexpr int thread_count(int fast_cores) { return std::clamp(fast_cores, 4, 6); }
static_assert(thread_count(0) == 4 && thread_count(4) == 4 && thread_count(5) == 5 && thread_count(12) == 6);

int speech_threads() {
#if defined(__APPLE__) && defined(__aarch64__)
    int cores = 0;
    size_t size = sizeof(cores);
    if (sysctlbyname("hw.perflevel0.physicalcpu", &cores, &size, nullptr, 0) == 0 && size == sizeof(cores))
        return thread_count(cores);
#endif
    return thread_count(0);
}

Json dictionary(const std::filesystem::path& path) {
    Json data(json_object_from_file(path.c_str()), json_object_put);
    if (!json_object_is_type(data.get(), json_type_object))
        throw runtime_error("Cannot load dictionary: " + path.string());
    return data;
}

bool valid_voice(std::string_view name) {
    return !name.empty() && name.size() <= 64 && name.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == name.npos;
}

std::vector<std::string> list_voices(zip_t* archive) {
    std::vector<std::string> names;
    const auto count = zip_get_num_entries(archive, 0);
    if (count < 0) throw runtime_error("Cannot list voices");
    for (zip_int64_t i = 0; i < count; ++i) {
        const char* entry = zip_get_name(archive, static_cast<zip_uint64_t>(i), 0);
        if (!entry) throw runtime_error("Cannot read voice name");
        std::string_view name(entry);
        if (!name.ends_with(".npy")) continue;
        name.remove_suffix(4);
        if (valid_voice(name)) names.emplace_back(name);
    }
    std::ranges::sort(names);
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

Voice read_style(zip_t* archive, std::string_view name, size_t tokens) {
    static_assert(std::endian::native == std::endian::little && sizeof(float) == 4);
    if (!valid_voice(name)) throw runtime_error("Expected a lowercase English voice name");
    const auto entry = std::string(name) + ".npy";
    zip_stat_t stat{};
    // Kitten 2 Mini English NPZ contains C-order float32 matrices in NPY v1.
    constexpr size_t rows = 510, header_size = 128;
    constexpr size_t size = header_size + rows * sizeof(Voice);
    if (zip_stat(archive, entry.c_str(), 0, &stat) != 0) throw runtime_error("Unknown voice: " + std::string(name));
    if (!(stat.valid & ZIP_STAT_SIZE) || stat.size != size) throw runtime_error("Invalid voice dimensions");
    std::unique_ptr<zip_file_t, decltype(&zip_fclose)> file(zip_fopen(archive, entry.c_str(), 0), zip_fclose);
    std::vector<char> buffer(size);
    if (!file || zip_fread(file.get(), buffer.data(), size) != size) throw runtime_error("Cannot read voice data");
    constexpr auto expected = "\x93NUMPY\x01\x00v\x00{'descr': '<f4', 'fortran_order': False, 'shape': (510, 256), }"sv;
    if (!std::string_view(buffer.data(), header_size).starts_with(expected))
        throw runtime_error("Unsupported NPY format");
    Voice style;
    const size_t row = std::min(tokens - 1, rows - 1);
    std::memcpy(style.data(), buffer.data() + header_size + row * sizeof(Voice), sizeof(Voice));
    for (float value : style)
        if (!std::isfinite(value)) throw runtime_error("Invalid style vector");
    return style;
}

std::vector<size_t> offsets(const Ort::Value& durations, size_t count, size_t samples) {
    auto info = durations.GetTensorTypeAndShapeInfo();
    if (info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64 || info.GetElementCount() != count)
        throw runtime_error("Expected one duration per input token");
    const auto* frames = durations.GetTensorData<int64_t>();
    std::vector<size_t> positions{0};
    for (size_t i = 0; i < count; ++i) {
        if (frames[i] < 0 || static_cast<size_t>(frames[i]) > (samples - positions.back()) / samples_per_frame)
            throw runtime_error("Invalid duration");
        positions.push_back(positions.back() + frames[i] * samples_per_frame);
    }
    if (positions.back() != samples) throw runtime_error("Waveform and durations disagree");
    return positions;
}
} // namespace

struct Engine::Impl {
    Speech render(Tokens& tokens, std::string_view text, std::string_view voice, float speed, bool first_chunk,
                  const std::stop_token& stop);
    Json lexicon, vocab;
    Overrides overrides;
    Archive voices;
    std::vector<std::string> voice_ids;
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "kitten"};
    Ort::Session session{nullptr};
    G2p g2p;
    Grammar grammar;

    Impl(const std::filesystem::path& dir, const Dictionaries& dictionaries, HourStyle hour_style)
        : lexicon(dictionary(dir / "g2p/cmu_misaki_us.json")), vocab(dictionary(dir / "vocab.json")),
          overrides(load_overrides(dictionaries, lexicon.get(), vocab.get())),
          voices(zip_open((dir / "voices_en.npz").c_str(), ZIP_RDONLY, nullptr), zip_discard) {
        if (!voices) throw runtime_error("Cannot open voices_en.npz");
        grammar = load_grammar(dir, hour_style);
        voice_ids = list_voices(voices.get());
        g2p = load_g2p(env, dir, dictionaries.g2p_model);
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(speech_threads());
        session = Ort::Session(env, (dir / "kitten_tts_2_mini.onnx").c_str(), options);
    }
};

Engine::Engine(const std::filesystem::path& dir, const std::filesystem::path& path, HourStyle hour_style)
    : Engine(std::make_unique<Impl>(resolve_model(dir), Dictionaries{{}, path, {}}, hour_style)) {}
Engine::Engine(std::unique_ptr<Impl> implementation) : impl(std::move(implementation)) {}
Engine Engine::with_dictionaries(const std::filesystem::path& dir, const Dictionaries& dictionaries,
                                 HourStyle hour_style) {
    return Engine(std::make_unique<Impl>(resolve_model(dir), dictionaries, hour_style));
}
Engine::~Engine() = default;
const std::vector<std::string>& Engine::voice_names() const noexcept { return impl->voice_ids; }

Speech Engine::speak(std::string_view text, std::string_view voice, float speed, ReadingProfile profile,
                     std::stop_token stop, ResumeFrom resume) {
    Speech all;
    stream(
        text, voice, speed,
        [&](Speech&& chunk) {
            for (auto& word : chunk.words) {
                word.begin_sample += all.samples.size();
                word.end_sample += all.samples.size();
                all.words.push_back(std::move(word));
            }
            all.samples.insert(all.samples.end(), chunk.samples.begin(), chunk.samples.end());
        },
        profile, std::move(stop), resume);
    return all;
}

void Engine::stream(std::string_view text, std::string_view voice, float speed,
                    const std::function<void(Speech&&)>& emit, ReadingProfile profile, std::stop_token stop,
                    ResumeFrom resume) {
    check_stop(stop);
    if (!(speed >= 0.5f && speed <= 2.f)) throw runtime_error("Speed must be between 0.5 and 2");
    bool first = true;
    encode(
        text, impl->lexicon.get(), impl->vocab.get(), impl->grammar,
        [&](Tokens& tokens) {
            check_stop(stop);
            auto speech = impl->render(tokens, text, voice, speed, first, stop);
            check_stop(stop);
            emit(std::move(speech));
            check_stop(stop);
            first = false;
        },
        profile, stop, resume, impl->overrides, impl->g2p);
}

Speech Engine::Impl::render(Tokens& tokens, std::string_view text, std::string_view voice, float speed,
                            bool first_chunk, const std::stop_token& stop) {
    auto style = read_style(voices.get(), voice, tokens.ids.size());
    auto cpu = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const int64_t ids_shape[]{1, static_cast<int64_t>(tokens.ids.size())}, style_shape[]{1, 256}, speed_shape[]{1};
    Ort::Value inputs[]{Ort::Value::CreateTensor(cpu, tokens.ids.data(), tokens.ids.size(), ids_shape, 2),
                        Ort::Value::CreateTensor(cpu, style.data(), style.size(), style_shape, 2),
                        Ort::Value::CreateTensor(cpu, &speed, 1, speed_shape, 1)};
    const char* names[]{"input_ids", "style", "speed"};
    const char* outputs[]{"waveform", "durations"};
    Ort::Value result[]{Ort::Value{nullptr}, Ort::Value{nullptr}};
    try {
        Ort::RunOptions options;
        // The callback unregisters (and waits for a racing request) before options
        // is destroyed. A termination flag belongs only to this single run.
        std::stop_callback interrupt(stop, [&options]() noexcept {
            // Use the nonthrowing API on the requesting thread. Even if the
            // backend cannot interrupt, discard its result on the worker.
            Ort::Status status{Ort::GetApi().RunOptionsSetTerminate(options)};
        });
        check_stop(stop);
        session.Run(options, names, inputs, 3, outputs, result, 2);
    } catch (const Ort::Exception&) {
        check_stop(stop);
        throw;
    }
    check_stop(stop);
    auto info = result[0].GetTensorTypeAndShapeInfo();
    auto n = info.GetElementCount();
    if (info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || n == 0 || n > size_t{sample_rate} * 180)
        throw runtime_error("Invalid waveform");
    auto pos = offsets(result[1], tokens.ids.size(), n);
    const auto* data = result[0].GetTensorData<float>();
    // Mini can start the first syllable inside its predicted padding token.
    // Keep one full frame before the first active frame, including the fade.
    size_t lead = 0;
    if (!first_chunk) {
        constexpr float threshold = 0.00316227766f; // -50 dBFS peak
        size_t onset = 0;
        while (onset < pos[1] && std::abs(data[onset]) < threshold) ++onset;
        pos[1] = onset / samples_per_frame * samples_per_frame;
        if (pos[1] > samples_per_frame) lead = pos[1] - samples_per_frame;
    }
    n = std::min(n, pos[tokens.ids.size() - 1] + samples_per_frame);
    Speech speech;
    speech.samples.assign(data + lead, data + n);
    n -= lead;
    for (float& value : speech.samples) {
        if (!std::isfinite(value)) throw runtime_error("Non-finite audio sample");
        value = std::clamp(value, -1.f, 1.f);
    }
    const auto fade = std::min<size_t>(120, n / 8);
    for (size_t i = 0; i < fade; ++i) {
        const float gain = float(i) / float(fade - 1);
        speech.samples[i] *= gain;
        speech.samples[n - i - 1] *= gain;
    }
    for (const auto& [first, last, begin, end, source] : tokens.spans)
        speech.words.push_back(
            {std::string(text.substr(begin, end - begin)), begin, end, pos[first] - lead, pos[last] - lead, source});
    return speech;
}
} // namespace kitten
