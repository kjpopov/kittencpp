import base64
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import wave


TOOL = Path(__file__).resolve().parents[1] / 'tools' / 'listening_review.py'


class ListeningReview(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.clip = self.root / 'one & two.wav'
        with wave.open(str(self.clip), 'wb') as audio:
            audio.setparams((1, 2, 24000, 0, 'NONE', ''))
            audio.writeframes(bytes(480))
        self.page = self.root / 'build-listening' / 'test.html'

    def generate(self, *args, expected=0, name='test'):
        result = subprocess.run([sys.executable, '-I', str(TOOL), '--name', name, *args],
                                cwd=self.root, capture_output=True, text=True)
        self.assertEqual(result.returncode, expected, result.stderr)

    def test_offline_groups(self):
        self.generate('--title', '<script>foo</script>', '--group', 'First', 'A & B', self.clip,
                      '--group', 'Second', '<b>cue</b>', self.clip)
        page = self.page.read_text(encoding='utf-8')
        self.assertIn('&lt;script&gt;foo&lt;/script&gt;', page)
        self.assertIn('one &amp; two.wav', page)
        self.assertIn('&lt;b&gt;cue&lt;/b&gt;', page)
        self.assertNotIn(str(self.root), page)
        self.assertEqual(page.count('<section>'), 2)
        self.assertEqual(page.count('data:audio/wav;base64,' + base64.b64encode(self.clip.read_bytes()).decode()), 2)
        self.generate('--group', 'Different', 'cue', self.clip, expected=2)
        self.assertEqual(self.page.read_text(encoding='utf-8'), page)

    def test_invalid_inputs(self):
        self.generate('--group', 'label', 'cue', expected=2)
        self.generate('--group', 'label', 'cue', self.clip, name='../outside', expected=2)
        self.assertFalse((self.root / 'outside.html').exists())
        self.clip.write_bytes(self.clip.read_bytes()[:-2])
        self.generate('--group', 'label', 'cue', self.clip, expected=2)
        self.assertFalse(self.page.exists())

    def test_chunk_extends_beyond_riff(self):
        self.clip.write_bytes(b'RIFF\x0c\0\0\0WAVEJUNK\x40\0\0\0')
        self.generate('--group', 'label', 'cue', self.clip, expected=2)
        self.assertFalse(self.page.exists())


if __name__ == '__main__':
    unittest.main()
