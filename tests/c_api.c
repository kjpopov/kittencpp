#include "kitten.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(test)                                                                                                    \
    do {                                                                                                               \
        if (!(test)) {                                                                                                 \
            fputs("Failed: " #test "\n", stderr);                                                                      \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

int main(int argc, char** argv) {
    CHECK(argc == 2);
    CHECK(kitten_abi_version() == KITTEN_ABI_VERSION && KITTEN_ABI_VERSION == 1);
    CHECK(kitten_sample_rate() == 24000);
    CHECK(sizeof(kitten_status) == 4);
    for (kitten_status code = -1; code <= KITTEN_OUT_OF_MEMORY; ++code) CHECK(*kitten_status_message(code));
    kitten_engine_destroy(NULL);
    kitten_speech_destroy(NULL);
    kitten_engine* engine = NULL;
    CHECK(kitten_engine_create_with_hour_style(argv[1], KITTEN_HOUR_AM_PM, NULL) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_create_with_hour_style(argv[1], -1, &engine) == KITTEN_INVALID_ARGUMENT && !engine);
    CHECK(kitten_engine_create_with_hour_style(argv[1], KITTEN_HOUR_HUNDREDS, &engine) == KITTEN_OK && engine);
    kitten_engine_destroy(engine);
#ifdef KITTEN_TEST_GRAMMAR
    CHECK(kitten_engine_create_with_hour_style(argv[1], KITTEN_HOUR_AM_PM, &engine) == KITTEN_OK && engine);
    kitten_engine_destroy(engine);
#else
    CHECK(kitten_engine_create_with_hour_style(argv[1], KITTEN_HOUR_AM_PM, &engine) == KITTEN_MODEL_ERROR && !engine);
#endif
    CHECK(kitten_engine_create(argv[1], NULL) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_create(NULL, &engine) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_create("", &engine) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_create("does-not-exist", &engine) == KITTEN_MODEL_ERROR && !engine);
    CHECK(kitten_engine_create(argv[1], &engine) == KITTEN_OK && engine);

    kitten_speech* speech = NULL;
    CHECK(kitten_engine_speak(NULL, "Hi", 2, "iris", 1, &speech) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_speak(engine, NULL, 1, "iris", 1, &speech) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_speak(engine, "Hi", SIZE_MAX, "iris", 1, &speech) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_speak(engine, "Hi", 2, NULL, 1, &speech) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_speak(engine, "Hi", 2, "iris", NAN, &speech) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_speak(engine, "Hi", 2, "iris", 1, NULL) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_speak(engine, "a\0b", 3, "iris", 1, &speech) == KITTEN_INVALID_ARGUMENT);
    const char* invalid[] = {
        "",     "\x80",     "\xc0\x80", "\xe0\x80\x80", "\xed\xa0\x80", "\xf0\x80\x80\x80", "\xf4\x90\x80\x80",
        "\xff", "\xe2\x82", "\xc3!"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        CHECK(kitten_engine_speak(engine, invalid[i], strlen(invalid[i]), "iris", 1, &speech) ==
              KITTEN_INVALID_ARGUMENT);
    }
    CHECK(kitten_engine_speak(engine, "Hi", 2, "absent", 1, &speech) == KITTEN_SYNTHESIS_ERROR && !speech);
    const char sentence[] = "🍏 Café. I re**ad** every day. ";
    char document[6 * (sizeof(sentence) - 1)]; // Explicit length, no terminator.
    for (size_t i = 0; i < sizeof(document); ++i) document[i] = sentence[i % (sizeof(sentence) - 1)];
    CHECK(kitten_engine_speak(engine, document, sizeof(document), "eleanor", 1, &speech) == KITTEN_OK && speech);
    kitten_speech* other = speech;
    CHECK(kitten_engine_speak(engine, "...", 3, "iris", 1, &other) == KITTEN_SYNTHESIS_ERROR && !other);
    CHECK(kitten_engine_speak(engine, "Hi", 2, "iris", 1.5f, &other) == KITTEN_OK && other);
    kitten_speech_destroy(other);
    kitten_engine_destroy(engine);

    size_t count = 1;
    CHECK(!kitten_speech_samples(NULL, &count) && count == 0);
    CHECK(!kitten_speech_samples(speech, NULL));
    const float* audio = kitten_speech_samples(speech, &count);
    CHECK(audio && count);
    int audible = 0;
    for (size_t i = 0; i < count; ++i) {
        CHECK(isfinite(audio[i]) && audio[i] >= -1 && audio[i] <= 1);
        if (audio[i] > 0.01f || audio[i] < -0.01f) audible = 1;
    }
    CHECK(audible);
    CHECK(kitten_speech_word_count(NULL) == 0);
    CHECK(kitten_speech_word_count(speech) == 30);
    size_t end_byte = 0, end_sample = 0;
    kitten_word word;
    for (size_t i = 0; i < 30; ++i) {
        CHECK(kitten_speech_word(speech, i, &word) == KITTEN_OK);
        CHECK(end_byte <= word.begin_byte && word.begin_byte < word.end_byte && word.end_byte <= sizeof(document));
        CHECK(end_sample <= word.begin_sample && word.begin_sample < word.end_sample && word.end_sample <= count);
        CHECK(strlen(word.text) == word.end_byte - word.begin_byte);
        CHECK(memcmp(document + word.begin_byte, word.text, strlen(word.text)) == 0);
        if (i % 5 == 2) CHECK(strcmp(word.text, "re**ad") == 0 && strcmp(word.source, "context") == 0);
        end_byte = word.end_byte;
        end_sample = word.end_sample;
    }
    CHECK(kitten_speech_word(speech, 30, &word) == KITTEN_INVALID_ARGUMENT && !word.text && !word.source);
    CHECK(kitten_speech_word(NULL, 0, &word) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_speech_word(speech, 0, NULL) == KITTEN_INVALID_ARGUMENT);
    kitten_speech_destroy(speech);
    return 0;
}
