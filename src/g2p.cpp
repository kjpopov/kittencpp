#include "frontend.hpp"
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace kitten {
namespace {
// G2P v1: preserve case and reserve IDs 0..3, matching Mini's English checkpoint.
constexpr std::string_view letters = "____AIOWYbdfhijklmnpstuvwz'-.BCDEFGHJKLMNPQRSTUVXZacegoqrxy";
// Apply Mini's final substitutions: alveolar tap -> T, glottal stop -> t.
constexpr std::array<std::string_view, 50> sounds{"",  "",  "",  "",  "A", "I", "O", "W", "Y", "b", "d", "f", "h",
                                                  "i", "j", "k", "l", "m", "n", "p", "s", "t", "u", "v", "w", "z",
                                                  "æ", "ð", "ŋ", "ɑ", "ɔ", "ə", "ɛ", "ɜ", "ɡ", "ɪ", "ɹ", "T", "ʃ",
                                                  "ʊ", "ʌ", "ʒ", "t", "ʤ", "ʧ", "ˈ", "ˌ", "θ", "ᵊ", "ᵻ"};

void validate(const Ort::Session& session) {
    Ort::AllocatorWithDefaultOptions allocator;
    auto version = session.GetModelMetadata().LookupCustomMetadataMapAllocated("kittencpp.g2p", allocator);
    auto tensor = [](const Ort::TypeInfo& info, ONNXTensorElementDataType type, int64_t size) {
        if (info.GetONNXType() != ONNX_TYPE_TENSOR) return false;
        auto t = info.GetTensorTypeAndShapeInfo();
        return t.GetElementType() == type && t.GetShape() == std::vector<int64_t>{size};
    };
    auto names = session.GetInputNames();
    std::ranges::sort(names);
    if (!version || std::string_view(version.get()) != "1" || names != std::vector<std::string>{"letters", "prefix"} ||
        session.GetOutputNames() != std::vector<std::string>{"logits"} ||
        !tensor(session.GetInputTypeInfo(0), ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, -1) ||
        !tensor(session.GetInputTypeInfo(1), ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, -1) ||
        !tensor(session.GetOutputTypeInfo(0), ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, sounds.size()))
        throw std::runtime_error("Expected a kittencpp G2P v1 model");
}

std::string predict(Ort::Session& session, std::string_view word, const std::stop_token& stop) {
    std::vector<int64_t> input{1}, prefix{1};
    for (const char c : word) {
        const auto id = letters.find(c);
        if (id == letters.npos || id < 4) return {};
        input.push_back(static_cast<int64_t>(id));
    }
    input.push_back(2);
    const char* names[]{"letters", "prefix"};
    const char* outputs[]{"logits"};
    auto cpu = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    auto tensor = [&](std::vector<int64_t>& ids) {
        const auto size = static_cast<int64_t>(ids.size());
        return Ort::Value::CreateTensor(cpu, ids.data(), ids.size(), &size, 1);
    };
    // Supply a fixed-size output buffer, including for replacement models.
    std::array<float, sounds.size()> scores{};
    constexpr int64_t count = sounds.size();
    auto logits = Ort::Value::CreateTensor(cpu, scores.data(), scores.size(), &count, 1);
    std::string phones;
    bool stress = false;
    while (prefix.size() < 64) {
        check_stop(stop);
        Ort::Value inputs[]{tensor(input), tensor(prefix)};
        session.Run(Ort::RunOptions{nullptr}, names, inputs, 2, outputs, &logits, 1);
        if (!std::ranges::all_of(scores, [](float x) { return std::isfinite(x); })) return {};
        const auto best = std::ranges::max_element(scores) - scores.begin();
        if (best == 2) return stress ? std::string{} : phones;
        // BART predicts a second start token before the first sound.
        if (best < 4 && !(best == 1 && prefix.size() == 1)) return {};
        const auto sound = sounds[static_cast<size_t>(best)];
        const bool mark = sound == "ˈ" || sound == "ˌ";
        if (mark && stress) return {};
        stress = mark;
        phones += sound;
        prefix.push_back(best);
    }
    return {}; // Never speak a truncated prediction.
}
} // namespace

G2p load_g2p(Ort::Env& env, const std::filesystem::path& dir, const std::optional<std::filesystem::path>& model) {
    if (!model) return {};
    const auto file = model->empty() ? dir / default_g2p : *model;
    if (model->empty() && !std::filesystem::exists(file)) return {};
    Ort::SessionOptions options;
    options.SetIntraOpNumThreads(1);
    auto session = std::make_shared<Ort::Session>(env, file.c_str(), options);
    validate(*session);
    return [session, cache = std::map<std::string, std::string, std::less<>>{}](std::string_view word,
                                                                                const std::stop_token& stop) mutable {
        if (auto it = cache.find(word); it != cache.end()) return it->second;
        auto reading = predict(*session, word, stop);
        if (cache.size() >= 1024) cache.clear();
        cache.emplace(word, reading);
        return reading;
    };
}
} // namespace kitten
