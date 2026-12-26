#include "kitten.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test)                                                                                                    \
    do {                                                                                                               \
        if (!(test)) {                                                                                                 \
            fputs("Failed: " #test "\n", stderr);                                                                      \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

struct playback {
    const kitten_speech* expected;
    kitten_request* stop;
    const char* first;
    const char* document;
    size_t chunks, samples, words;
};

static void* stop_reading(void* request) {
    kitten_request_cancel(request);
    kitten_request_cancel(request);
    return NULL;
}

static int32_t receive(const kitten_speech* chunk, size_t offset, void* user) {
    struct playback* p = user;
    CHECK(p && p->samples == offset);
    size_t n = 0;
    CHECK(kitten_speech_samples(chunk, &n) && n && kitten_speech_word_count(chunk));
    ++p->chunks;
    for (size_t i = 0; i < kitten_speech_word_count(chunk); ++i) {
        kitten_word w;
        CHECK(kitten_speech_word(chunk, i, &w) == KITTEN_OK);
        CHECK(w.begin_sample < w.end_sample && w.end_sample <= n);
        if (!p->words && p->first) {
            CHECK(strcmp(w.text, p->first) == 0);
            CHECK(w.begin_byte == (size_t)(strstr(p->document, p->first) - p->document));
        }
        if (!strcmp(w.text, "re**ad")) CHECK(!strcmp(w.source, "context"));
        if (p->expected) {
            kitten_word other;
            CHECK(kitten_speech_word(p->expected, p->words, &other) == KITTEN_OK);
            CHECK(w.begin_byte == other.begin_byte && w.end_byte == other.end_byte);
            CHECK(!strcmp(w.text, other.text) && !strcmp(w.source, other.source));
            CHECK(offset + w.begin_sample == other.begin_sample && offset + w.end_sample == other.end_sample);
        }
        ++p->words;
    }
    p->samples += n;
    if (p->stop) {
        // Block the consumer until a second thread finishes cancelling this request.
        pthread_t controller;
        CHECK(pthread_create(&controller, NULL, stop_reading, p->stop) == 0);
        CHECK(pthread_join(controller, NULL) == 0);
    }
    return 0;
}

static int32_t stop_here(const kitten_speech* chunk, size_t offset, void* user) {
    CHECK(chunk && !offset && !user);
    return 1;
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    kitten_engine* engine = NULL;
    CHECK(kitten_engine_create(argv[1], &engine) == KITTEN_OK);
    const char* voices[] = {"danny",  "diana", "edith", "eleanor", "grace",  "iris",
                            "martha", "max",   "otis",  "serena",  "vincent"};
    CHECK(kitten_engine_voice_count(engine) == 11 && !kitten_engine_voice_count(NULL));
    CHECK(!kitten_engine_voice_name(NULL, 0) && !kitten_engine_voice_name(engine, 11));
    for (size_t i = 0; i < 11; ++i) {
        const char* name = kitten_engine_voice_name(engine, i);
        CHECK(name && !strcmp(name, voices[i]));
    }
    const char* voice = kitten_engine_voice_name(engine, 3);
    kitten_request* request = NULL;
    CHECK(kitten_request_create(NULL) == KITTEN_INVALID_ARGUMENT);
    kitten_request_cancel(NULL);
    kitten_request_destroy(NULL);
    CHECK(strcmp(kitten_status_message(KITTEN_CANCELLED), "Unknown status"));
    const char text[] = "🍏 Café. I re**ad** every day. The children crossed the bridge. "
                        "The quiet river ran between the trees. We sat beside the water for a while. "
                        "The sun was setting behind the hills.";
    const size_t len = sizeof(text) - 1;
    kitten_speech* whole = NULL;
    CHECK(kitten_engine_speak(engine, text, len, voice, 1, &whole) == KITTEN_OK);
    struct playback p = {.expected = whole};
    CHECK(kitten_request_create(&request) == KITTEN_OK);
    CHECK(kitten_engine_stream(engine, request, text, len, voice, 1, NULL, receive, &p) == KITTEN_OK);
    size_t samples = 0;
    CHECK(kitten_speech_samples(whole, &samples));
    CHECK(p.chunks > 1 && p.samples == samples && p.words == kitten_speech_word_count(whole));
    kitten_speech_destroy(whole);
    CHECK(kitten_engine_stream(engine, request, text, len, voice, 1, NULL, stop_here, NULL) == KITTEN_INVALID_ARGUMENT);
    kitten_request_destroy(request);

    CHECK(kitten_request_create(&request) == KITTEN_OK);
    p = (struct playback){.stop = request};
    CHECK(kitten_engine_stream(engine, request, text, len, voice, 1, NULL, receive, &p) == KITTEN_CANCELLED);
    CHECK(p.chunks == 1 && p.samples < samples);
    kitten_request_destroy(request);
    CHECK(kitten_request_create(&request) == KITTEN_OK);
    kitten_request_cancel(request);
    CHECK(kitten_engine_stream(engine, request, text, len, voice, 1, NULL, receive, NULL) == KITTEN_CANCELLED);
    kitten_request_destroy(request);
    CHECK(kitten_request_create(&request) == KITTEN_OK);
    CHECK(kitten_engine_stream(engine, request, "Hi", 2, voice, 1, NULL, stop_here, NULL) == KITTEN_CANCELLED);
    kitten_request_destroy(request);

    const char doc[] = "# Hello\n\n🍏 Café. I re**ad** every day.";
    const char* starts[] = {"re**ad", "I", "Café"};
    kitten_stream_options opts = {0};
    opts.resume_byte = (size_t)(strstr(doc, "ad**") - doc);
    const int32_t profiles[] = {KITTEN_INTERACTIVE, KITTEN_NARRATION, KITTEN_ADAPTIVE};
    const int32_t boundaries[] = {KITTEN_WORD, KITTEN_SENTENCE, KITTEN_PARAGRAPH};
    for (size_t i = 0; i < 3; ++i) {
        opts.profile = profiles[i];
        opts.boundary = boundaries[i];
        p = (struct playback){.first = starts[i], .document = doc};
        CHECK(kitten_request_create(&request) == KITTEN_OK);
        CHECK(kitten_engine_stream(engine, request, doc, sizeof(doc) - 1, voice, 1, &opts, receive, &p) == KITTEN_OK);
        CHECK(p.words == i + 3);
        kitten_request_destroy(request);
    }
    CHECK(kitten_request_create(&request) == KITTEN_OK);
    opts.resume_byte = len;
    CHECK(kitten_engine_stream(engine, request, text, len, voice, 1, &opts, receive, NULL) == KITTEN_OK);
    kitten_request_destroy(request);
    CHECK(kitten_request_create(&request) == KITTEN_OK);
    CHECK(kitten_engine_stream(engine, NULL, text, len, voice, 1, NULL, receive, NULL) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_stream(engine, request, text, len, voice, 1, NULL, NULL, NULL) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_stream(engine, request, "\xff", 1, voice, 1, NULL, receive, NULL) == KITTEN_INVALID_ARGUMENT);
    opts.resume_byte = len + 1;
    CHECK(kitten_engine_stream(engine, request, text, len, voice, 1, &opts, receive, NULL) == KITTEN_INVALID_ARGUMENT);
    opts = (kitten_stream_options){.boundary = -1};
    CHECK(kitten_engine_stream(engine, request, text, len, voice, 1, &opts, receive, NULL) == KITTEN_INVALID_ARGUMENT);
    opts = (kitten_stream_options){.profile = 256};
    CHECK(kitten_engine_stream(engine, request, text, len, voice, 1, &opts, receive, NULL) == KITTEN_INVALID_ARGUMENT);
    CHECK(kitten_engine_stream(engine, request, text, len, "absent", 1, NULL, receive, NULL) == KITTEN_SYNTHESIS_ERROR);
    kitten_request_destroy(request);
    kitten_engine_destroy(engine);
    return 0;
}
