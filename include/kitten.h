#ifndef KITTEN_H
#define KITTEN_H
#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#ifdef KITTEN_C_EXPORTS
#define KITTEN_API __declspec(dllexport)
#else
#define KITTEN_API __declspec(dllimport)
#endif
#else
#define KITTEN_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define KITTEN_ABI_VERSION 1

typedef struct kitten_engine kitten_engine;
typedef struct kitten_speech kitten_speech;
typedef int32_t kitten_status;
enum {
    KITTEN_OK = 0,
    KITTEN_INVALID_ARGUMENT = 1,
    KITTEN_MODEL_ERROR = 2,
    KITTEN_SYNTHESIS_ERROR = 3,
    KITTEN_OUT_OF_MEMORY = 4
};

// Frozen v1 layout. Half-open UTF-8 byte offsets in the original input and
// mono sample offsets in the complete recording. Both strings are borrowed
// from the recording, NUL-terminated and valid until kitten_speech_destroy.
typedef struct kitten_word {
    size_t begin_byte, end_byte;
    size_t begin_sample, end_sample;
    const char* text;
    const char* source;
} kitten_word;

KITTEN_API uint32_t kitten_abi_version(void);
KITTEN_API uint32_t kitten_sample_rate(void);
// Static message. Never free the returned string.
KITTEN_API const char* kitten_status_message(kitten_status status);

// Pass a trusted NUL-terminated UTF-8 directory. Use each engine from one
// thread at a time. Destroy any previous engine before reusing its output
// variable. This call overwrites *out and sets it to NULL on failure.
KITTEN_API kitten_status kitten_engine_create(const char* model_dir, kitten_engine** out);
KITTEN_API void kitten_engine_destroy(kitten_engine* engine);

// Synchronous. Input buffers are borrowed only for this call. Pass up to 1 MiB
// of nonempty UTF-8 without NULs, a NUL-terminated voice name and speed in [0.5, 2].
// The caller owns the returned recording independently of the engine.
// Destroy any previous recording before reusing its output variable.
// This call overwrites *out and sets it to NULL on failure.
KITTEN_API kitten_status kitten_engine_speak(kitten_engine* engine, const char* text, size_t text_bytes,
                                             const char* voice, float speed, kitten_speech** out);
// Both destroy functions accept NULL. Destroy each live handle exactly once.
KITTEN_API void kitten_speech_destroy(kitten_speech* speech);

// Borrowed mono float32 samples in [-1, 1]. Valid until kitten_speech_destroy.
// Returns NULL on invalid arguments. count is required and counts samples.
KITTEN_API const float* kitten_speech_samples(const kitten_speech* speech, size_t* count);
KITTEN_API size_t kitten_speech_word_count(const kitten_speech* speech);
// Zero-based index. An invalid index returns KITTEN_INVALID_ARGUMENT and
// clears *out. Copy the strings before releasing the recording.
KITTEN_API kitten_status kitten_speech_word(const kitten_speech* speech, size_t index, kitten_word* out);

#ifdef __cplusplus
}
#endif
#endif
