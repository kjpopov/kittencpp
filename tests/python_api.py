"""Exercise the shared library, including stop with a blocked consumer."""

import copy
import ctypes
import subprocess
import sys
import unittest
from concurrent.futures import ThreadPoolExecutor
from dataclasses import replace
from pathlib import Path
from threading import Event

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python" / "src"))
from kittencpp import Cancelled, Engine, KittenError, Request

LIB_PATH = sys.argv.pop(1)
LIB = ctypes.CDLL(LIB_PATH)
MODEL = Path(sys.argv.pop(1))
VOICE = "eleanor"
TEXT = (
    "🍏 Café. I re**ad** every day. The children crossed the bridge. "
    "The quiet river ran between the trees. We sat beside the water for a while. "
    "The sun was setting behind the hills."
)


class Bindings(unittest.TestCase):
    def setUp(self):
        self.engine = Engine(MODEL, library=LIB)
        self.addCleanup(self.engine.close)

    def test_recording_and_stream(self):
        with self.engine as engine:
            self.assertEqual(engine.sample_rate, 24000)
            self.assertIn(VOICE, engine.voices)
            self.assertEqual(engine.voices, tuple(sorted(set(engine.voices))))
            recording = engine.speak(TEXT, VOICE)
            chunks = []
            engine.stream(TEXT, VOICE, chunks.append)
        # All native recordings and the engine have now been freed.
        self.assertGreater(len(chunks), 1)
        words = []
        total = 0
        for chunk in chunks:
            self.assertEqual(chunk.sample_offset, total)
            self.assertEqual(chunk.samples.format, "f")
            self.assertGreater(max(chunk.samples), 0)
            for w in chunk.words:
                self.assertEqual(TEXT.encode()[w.begin_byte : w.end_byte].decode(), w.text)
                self.assertTrue(0 <= w.begin_sample < w.end_sample <= len(chunk.samples))
                words.append(
                    replace(w, begin_sample=total + w.begin_sample, end_sample=total + w.end_sample)
                )
            total += len(chunk.samples)
        self.assertEqual(recording.sample_offset, 0)
        self.assertEqual(len(recording.samples), total)
        self.assertGreater(max(recording.samples), 0)
        self.assertEqual(recording.words, tuple(words))
        self.assertIn(("re**ad", "context"), [(w.text, w.source) for w in words])
        with self.assertRaises(RuntimeError):
            engine.speak("Hello", VOICE)

    def test_resume(self):
        doc = "# Hello\n\n🍏 Café. I re**ad** every day."
        offset = doc.encode().index(b"ad**")
        for boundary, profile, first in [
            ("word", "interactive", "re**ad"),
            ("sentence", "narration", "I"),
            ("paragraph", "adaptive", "Café"),
        ]:
            chunks = []
            self.engine.stream(
                doc,
                VOICE,
                chunks.append,
                resume_byte=offset,
                boundary=boundary,
                profile=profile,
                speed=1.25,
            )
            self.assertEqual(chunks[0].sample_offset, 0)
            word = chunks[0].words[0]
            self.assertEqual(
                (word.text, word.begin_byte), (first, doc.encode().index(first.encode()))
            )
        self.engine.stream(doc, VOICE, self.fail, resume_byte=len(doc.encode()))

    def _stop_with_blocked_consumer(self):
        entered, wake = Event(), Event()
        request = Request()
        retained = []

        def consume(chunk):
            retained.append(chunk)
            entered.set()
            self.assertTrue(wake.wait(30))

        with ThreadPoolExecutor(max_workers=1) as pool:
            future = pool.submit(self.engine.stream, TEXT, VOICE, consume, request=request)
            try:
                self.assertTrue(entered.wait(30))
                for owner in (request, self.engine):
                    with self.assertRaises(TypeError):
                        copy.copy(owner)
                with self.assertRaises(RuntimeError):
                    self.engine.close()
                with self.assertRaises(RuntimeError):
                    self.engine.speak("Hello", VOICE)
                request.cancel()
                request.cancel()
            finally:
                wake.set()
            with self.assertRaises(Cancelled):
                future.result(timeout=30)
        self.assertEqual(len(retained), 1)
        self.assertGreater(max(retained[0].samples), 0)
        with self.assertRaises(RuntimeError):
            self.engine.stream(TEXT, VOICE, self.fail, request=request)
        self.engine.stream("Hello", VOICE, lambda chunk: request.cancel())

    def test_precancel_and_callback_error(self):
        request = Request()
        request.cancel()
        with self.assertRaises(Cancelled):
            self.engine.stream("Hello", VOICE, self.fail, request=request)
        failure = KeyboardInterrupt()

        def fail(chunk):
            raise failure

        with self.assertRaises(KeyboardInterrupt) as caught:
            self.engine.stream("Hello", VOICE, fail)
        self.assertIs(caught.exception, failure)
        self.assertEqual(self.engine.speak("Hi", VOICE).words[0].text, "Hi")

    def test_hour_style(self):
        with self.assertRaises(ValueError):
            Engine(MODEL, library=LIB, hour_style="unknown")
        # A basic build has no clock normalization. The bundled grammar has a
        # single generated word for the entire time.
        default = self.engine.speak("17:00", VOICE)
        if len(default.words) != 1:
            with self.assertRaises(KittenError):
                Engine(MODEL, library=LIB, hour_style="am-pm")
            return
        with Engine(MODEL, library=LIB, hour_style="am-pm") as reader:
            reference = self.engine.speak("5:00 PM", VOICE)
            spoken = reader.speak("17:00", VOICE)
            chunks = []
            text = "Café. [17&#58;**00**](url)"
            reader.stream(text, VOICE, chunks.append, resume_byte=text.encode().index(b"58"))
            self.assertEqual(len(chunks), 1)
            self.assertEqual(len(chunks[0].words), 1)
            word = chunks[0].words[0]
            self.assertEqual(
                (word.text, word.begin_byte, word.end_byte, word.source),
                ("17&#58;**00", 8, 19, "generated"),
            )
            self.assertEqual(spoken.words, (replace(reference.words[0], text="17:00", end_byte=5),))
            self.assertEqual(
                (word.begin_sample, word.end_sample),
                (spoken.words[0].begin_sample, spoken.words[0].end_sample),
            )
            self.assertEqual(self.engine.speak("17:00", VOICE).words, default.words)

    def test_source_install_requires_library(self):
        with self.assertRaisesRegex(KittenError, "platform wheel.*library="):
            Engine(MODEL)

    def test_input_errors(self):
        with self.assertRaises(TypeError):
            Engine(MODEL, library="libkitten_c")
        with self.assertRaises(TypeError):
            self.engine.stream("Hey", VOICE, self.fail, request=object())
        with self.assertRaises(KittenError):
            Engine(MODEL / "missing", library=LIB)
        with self.assertRaises(KittenError):
            self.engine.speak("Hi", "absent")
        for opts in [
            {"profile": "bad"},
            {"boundary": "bad"},
            {"resume_byte": -1},
            {"resume_byte": 2**64},
            {"speed": float("nan")},
        ]:
            with self.assertRaises(ValueError):
                self.engine.stream("Hi", VOICE, self.fail, **opts)
        for text, voice in [("", VOICE), ("Hi\0there", VOICE), ("Hi", "eleanor\0more")]:
            with self.assertRaises(ValueError):
                self.engine.speak(text, voice)


class Cancellation(unittest.TestCase):
    def test_stop(self):
        # Executor shutdown waits even after Future.result times out. Bound the
        # whole scenario, including native calls and worker teardown.
        subprocess.run(
            [
                sys.executable,
                "-IB",
                __file__,
                LIB_PATH,
                MODEL,
                "Bindings._stop_with_blocked_consumer",
            ],
            timeout=65,
            check=True,
        )


if __name__ == "__main__":
    unittest.main()
