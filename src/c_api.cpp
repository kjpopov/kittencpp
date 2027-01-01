#include "kitten.h"
#include "kitten.hpp"
#include <atomic>
#include <new>
#include <string_view>
#include <utility>

struct kitten_engine {
    kitten::Engine value;
};

struct kitten_speech {
    kitten::Speech value;
};

struct kitten_request {
    std::stop_source stop;
    std::atomic_flag started{};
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

bool valid_input(const kitten_engine* engine, const char* text, size_t count, const char* voice, float speed) {
    return engine && text && count && count <= kitten::max_input_bytes && voice && *voice && speed >= 0.5f &&
           speed <= 2.f && valid_text({text, count});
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
    case KITTEN_CANCELLED:
        return "Speech synthesis cancelled";
    default:
        return "Unknown status";
    }
}

kitten_status kitten_engine_create(const char* model_dir, kitten_engine** out) {
    return kitten_engine_create_with_hour_style(model_dir, KITTEN_HOUR_HUNDREDS, out);
}

kitten_status kitten_engine_create_with_hour_style(const char* model_dir, int32_t hour_style, kitten_engine** out) {
    if (!out) return KITTEN_INVALID_ARGUMENT;
    *out = nullptr;
    if (!model_dir || !*model_dir || !valid_text(model_dir)) return KITTEN_INVALID_ARGUMENT;
    if (hour_style != KITTEN_HOUR_HUNDREDS && hour_style != KITTEN_HOUR_AM_PM) return KITTEN_INVALID_ARGUMENT;
    const auto style = hour_style == KITTEN_HOUR_AM_PM ? kitten::HourStyle::am_pm : kitten::HourStyle::hundreds;
    try {
        *out = new kitten_engine{kitten::Engine(model_dir, {}, style)};
        return KITTEN_OK;
    } catch (const std::bad_alloc&) {
        return KITTEN_OUT_OF_MEMORY;
    } catch (...) {
        return KITTEN_MODEL_ERROR;
    }
}

void kitten_engine_destroy(kitten_engine* engine) { delete engine; }

size_t kitten_engine_voice_count(const kitten_engine* engine) {
    return engine ? engine->value.voice_names().size() : 0;
}

const char* kitten_engine_voice_name(const kitten_engine* engine, size_t index) {
    return index < kitten_engine_voice_count(engine) ? engine->value.voice_names()[index].c_str() : nullptr;
}

kitten_status kitten_request_create(kitten_request** out) {
    if (!out) return KITTEN_INVALID_ARGUMENT;
    *out = nullptr;
    try {
        *out = new kitten_request;
        return KITTEN_OK;
    } catch (const std::bad_alloc&) {
        return KITTEN_OUT_OF_MEMORY;
    } catch (...) {
        return KITTEN_SYNTHESIS_ERROR;
    }
}

void kitten_request_cancel(kitten_request* request) {
    if (request) request->stop.request_stop();
}

void kitten_request_destroy(kitten_request* request) { delete request; }

kitten_status kitten_engine_stream(kitten_engine* engine, kitten_request* request, const char* text, size_t text_bytes,
                                   const char* voice, float speed, const kitten_stream_options* options,
                                   kitten_chunk_callback receive, void* user) {
    const auto opts = options ? *options : kitten_stream_options{};
    if (!request || !receive || !valid_input(engine, text, text_bytes, voice, speed) || opts.resume_byte > text_bytes ||
        opts.profile < KITTEN_ADAPTIVE || opts.profile > KITTEN_NARRATION || opts.boundary < KITTEN_WORD ||
        opts.boundary > KITTEN_PARAGRAPH)
        return KITTEN_INVALID_ARGUMENT;

    if (request->started.test_and_set()) return KITTEN_INVALID_ARGUMENT;

    constexpr kitten::ReadingProfile profiles[]{kitten::ReadingProfile::adaptive, kitten::ReadingProfile::interactive,
                                                kitten::ReadingProfile::narration};
    constexpr kitten::ResumeBoundary boundaries[]{kitten::ResumeBoundary::word, kitten::ResumeBoundary::sentence,
                                                  kitten::ResumeBoundary::paragraph};
    try {
        size_t offset = 0;
        engine->value.stream({text, text_bytes}, voice, speed,
                             [&](kitten::Speech&& speech) {
                                 const kitten_speech chunk{std::move(speech)};
                                 if (receive(&chunk, offset, user) != 0) request->stop.request_stop();
                                 offset += chunk.value.samples.size();
                             },
                             profiles[opts.profile], request->stop.get_token(),
                             {opts.resume_byte, boundaries[opts.boundary]});
        return KITTEN_OK;
    } catch (const kitten::Cancelled&) {
        return KITTEN_CANCELLED;
    } catch (const std::bad_alloc&) {
        return KITTEN_OUT_OF_MEMORY;
    } catch (...) {
        return KITTEN_SYNTHESIS_ERROR;
    }
}

kitten_status kitten_engine_speak(kitten_engine* engine, const char* text, size_t text_bytes, const char* voice,
                                  float speed, kitten_speech** out) {
    if (!out) return KITTEN_INVALID_ARGUMENT;
    *out = nullptr;
    if (!valid_input(engine, text, text_bytes, voice, speed)) return KITTEN_INVALID_ARGUMENT;
    try {
        *out = new kitten_speech{engine->value.speak({text, text_bytes}, voice, speed)};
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
