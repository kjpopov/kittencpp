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
typedef struct kitten_request kitten_request;
typedef int32_t kitten_status;
enum {
    KITTEN_OK = 0,
    KITTEN_INVALID_ARGUMENT = 1,
    KITTEN_MODEL_ERROR = 2,
    KITTEN_SYNTHESIS_ERROR = 3,
    KITTEN_OUT_OF_MEMORY = 4,
    KITTEN_CANCELLED = 5
};

// Frozen v1 layout. Half-open UTF-8 byte offsets in the original input and
// mono sample offsets within this recording or chunk. Both strings are
// NUL-terminated and borrowed for the lifetime of the recording or callback.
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
// Library 1.2+. Same ownership as kitten_engine_create (default: hundreds).
// AM/PM requires the English grammar. Both styles preserve midnight and noon.
enum { KITTEN_HOUR_HUNDREDS = 0, KITTEN_HOUR_AM_PM = 1 };
KITTEN_API kitten_status kitten_engine_create_with_hour_style(const char* model_dir, int32_t hour_style,
                                                              kitten_engine** out);
KITTEN_API void kitten_engine_destroy(kitten_engine* engine);

// Alphabetical names borrowed until engine destruction. A NULL engine gives
// zero voices. A NULL engine or invalid zero-based index gives a NULL name.
KITTEN_API size_t kitten_engine_voice_count(const kitten_engine* engine);
KITTEN_API const char* kitten_engine_voice_name(const kitten_engine* engine, size_t index);

// Synchronous. Input buffers are borrowed only for this call. Pass up to 1 MiB
// of nonempty UTF-8 without NULs, a NUL-terminated voice name and speed in [0.5, 2].
// The caller owns the returned recording independently of the engine.
// Destroy any previous recording before reusing its output variable.
// This call overwrites *out and sets it to NULL on failure.
KITTEN_API kitten_status kitten_engine_speak(kitten_engine* engine, const char* text, size_t text_bytes,
                                             const char* voice, float speed, kitten_speech** out);
// All destroy functions accept NULL. Destroy each live handle exactly once.
KITTEN_API void kitten_speech_destroy(kitten_speech* speech);

// Borrowed mono float32 samples in [-1, 1]. Valid for the recording or callback lifetime.
// Returns NULL on invalid arguments. count is required and counts samples.
KITTEN_API const float* kitten_speech_samples(const kitten_speech* speech, size_t* count);
KITTEN_API size_t kitten_speech_word_count(const kitten_speech* speech);
// Zero-based index. An invalid index returns KITTEN_INVALID_ARGUMENT and
// clears *out. Copy strings before releasing a recording or returning from a callback.
KITTEN_API kitten_status kitten_speech_word(const kitten_speech* speech, size_t index, kitten_word* out);

enum { KITTEN_ADAPTIVE = 0, KITTEN_INTERACTIVE = 1, KITTEN_NARRATION = 2 };
enum { KITTEN_WORD = 0, KITTEN_SENTENCE = 1, KITTEN_PARAGRAPH = 2 };
// Frozen layout. Zero initialization starts at the beginning in adaptive mode.
typedef struct kitten_stream_options {
    size_t resume_byte; // Original UTF-8 byte position, through text_bytes inclusive.
    int32_t boundary;   // KITTEN_WORD, KITTEN_SENTENCE or KITTEN_PARAGRAPH.
    int32_t profile;    // KITTEN_ADAPTIVE, KITTEN_INTERACTIVE or KITTEN_NARRATION.
} kitten_stream_options;

// One request per stream. Creation overwrites *out (NULL on failure); destroy
// any previous request first. Cancellation is idempotent and safe from another
// thread or the callback, even before streaming starts. It cannot unblock a
// callback. Destroy only after streaming and all cancellation calls return.
KITTEN_API kitten_status kitten_request_create(kitten_request** out);
KITTEN_API void kitten_request_cancel(kitten_request* request);
KITTEN_API void kitten_request_destroy(kitten_request* request);

// Borrow chunk and its contents only during the callback. Never destroy it.
// Add sample_offset to chunk sample positions for the timeline of this stream.
// Return zero to continue or nonzero to stop with KITTEN_CANCELLED.
typedef int32_t (*kitten_chunk_callback)(const kitten_speech* chunk, size_t sample_offset, void* user);
// Same inputs as speak. Pass NULL options for defaults. Calls receive on the
// calling thread; keep inputs and user data alive until stream returns. Do not
// reenter the engine or let exceptions cross the callback boundary.
KITTEN_API kitten_status kitten_engine_stream(kitten_engine* engine, kitten_request* request, const char* text,
                                              size_t text_bytes, const char* voice, float speed,
                                              const kitten_stream_options* options, kitten_chunk_callback receive,
                                              void* user);

#ifdef __cplusplus
}
#endif
#endif
