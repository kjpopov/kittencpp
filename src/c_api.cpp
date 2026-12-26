#include "kitten.h"
#include "kitten.hpp"
#include <new>
#include <string_view>

struct kitten_engine {
    kitten::Engine value;
};

struct kitten_speech {
    kitten::Speech value;
};

namespace {
// Check UTF-8 at the language boundary so callers can decode returned text
// and use its byte ranges in the original document.
bool valid_text(std::string_view bytes) {
    while (!bytes.empty()) {
        const auto lead = static_cast<unsigned char>(bytes.front());
        bytes.remove_prefix(1);
        if (lead == 0) return false;
        if (lead < 0x80) continue;
        if (lead < 0xc2 || lead > 0xf4) return false;
        const size_t extra = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
        if (bytes.size() < extra) return false;
        const auto next = static_cast<unsigned char>(bytes.front());
        // Exclude overlong encodings, surrogates and values above U+10FFFF.
        if ((lead == 0xe0 && next < 0xa0) || (lead == 0xed && next >= 0xa0) || (lead == 0xf0 && next < 0x90) ||
            (lead == 0xf4 && next >= 0x90))
            return false;
        for (char byte : bytes.substr(0, extra)) {
            if ((static_cast<unsigned char>(byte) & 0xc0U) != 0x80) return false;
        }
        bytes.remove_prefix(extra);
    }
    return true;
}
} // namespace

extern "C" {
uint32_t kitten_abi_version(void) { return KITTEN_ABI_VERSION; }
uint32_t kitten_sample_rate(void) { return kitten::sample_rate; }

const char* kitten_status_message(kitten_status status) {
    switch (status) {
    case KITTEN_OK:
        return "Success";
    case KITTEN_INVALID_ARGUMENT:
        return "Invalid argument";
    case KITTEN_MODEL_ERROR:
        return "Cannot load speech model";
    case KITTEN_SYNTHESIS_ERROR:
        return "Speech synthesis failed";
    case KITTEN_OUT_OF_MEMORY:
        return "Out of memory";
    default:
        return "Unknown status";
    }
}

kitten_status kitten_engine_create(const char* model_dir, kitten_engine** out) {
    if (!out) return KITTEN_INVALID_ARGUMENT;
    *out = nullptr;
    if (!model_dir || !*model_dir || !valid_text(model_dir)) return KITTEN_INVALID_ARGUMENT;
    try {
        *out = new kitten_engine{kitten::Engine(model_dir)};
        return KITTEN_OK;
    } catch (const std::bad_alloc&) {
        return KITTEN_OUT_OF_MEMORY;
    } catch (...) {
        return KITTEN_MODEL_ERROR;
    }
}

void kitten_engine_destroy(kitten_engine* engine) { delete engine; }

kitten_status kitten_engine_speak(kitten_engine* engine, const char* text, size_t text_bytes, const char* voice,
                                  float speed, kitten_speech** out) {
    if (!out) return KITTEN_INVALID_ARGUMENT;
    *out = nullptr;
    if (!engine || !text || !text_bytes || text_bytes > kitten::max_input_bytes || !voice || !*voice ||
        !(speed >= 0.5f && speed <= 2.f))
        return KITTEN_INVALID_ARGUMENT;
    const std::string_view document(text, text_bytes);
    if (!valid_text(document)) return KITTEN_INVALID_ARGUMENT;
    try {
        *out = new kitten_speech{engine->value.speak(document, voice, speed)};
        return KITTEN_OK;
    } catch (const std::bad_alloc&) {
        return KITTEN_OUT_OF_MEMORY;
    } catch (...) {
        return KITTEN_SYNTHESIS_ERROR;
    }
}

void kitten_speech_destroy(kitten_speech* speech) { delete speech; }

const float* kitten_speech_samples(const kitten_speech* speech, size_t* count) {
    if (!count) return nullptr;
    *count = speech ? speech->value.samples.size() : 0;
    return speech ? speech->value.samples.data() : nullptr;
}

size_t kitten_speech_word_count(const kitten_speech* speech) { return speech ? speech->value.words.size() : 0; }

kitten_status kitten_speech_word(const kitten_speech* speech, size_t index, kitten_word* out) {
    if (!out) return KITTEN_INVALID_ARGUMENT;
    if (!speech || index >= speech->value.words.size()) {
        *out = {};
        return KITTEN_INVALID_ARGUMENT;
    }
    const auto& word = speech->value.words[index];
    *out = {word.begin_byte, word.end_byte, word.begin_sample, word.end_sample, word.text.c_str(), word.source.c_str()};
    return KITTEN_OK;
}
} // extern "C"
