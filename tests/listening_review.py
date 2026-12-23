import base64
import io
import json
from pathlib import Path
import re
import runpy
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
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

    def test_blind_pairs_match_private_key(self):
        other = self.root / 'alternative.wav'
        # A source WAV can carry identifying information outside its PCM data.
        with wave.open(str(other), 'wb') as audio:
            audio.setparams((1, 2, 24000, 0, 'NONE', ''))
            audio.writeframes(b'\x01\x00' * 240)
        with other.open('ab') as out:
            out.write(b'alternative.wav')
        pair = ['--pair', '<Voice>', 'How is the pause?', self.clip, other]
        self.generate(*pair, '--pair', 'Voice 2', 'How is the pace?', other, self.clip)
        page = self.page.read_text(encoding='utf-8')
        self.assertIn('&lt;Voice&gt;', page)
        self.assertNotIn('alternative.wav', page)
        self.assertNotIn('one &amp; two.wav', page)
        self.assertNotIn(str(self.root), page)
        session = re.search(r'data-session="([0-9a-f]{32})"', page)[1]
        key_path = self.page.parent / 'keys' / (session + '.json')
        key = json.loads(key_path.read_text(encoding='utf-8'))
        self.assertEqual(key['session'], session)
        self.assertCountEqual([pair['label'] for pair in key['pairs']], ['<Voice>', 'Voice 2'])
        sections = page.split('<section>')[1:]
        self.assertEqual(len(sections), 2)
        for index, (section, entry) in enumerate(zip(sections, key['pairs']), 1):
            self.assertEqual(entry['pair'], index)
            self.assertIn(entry['focus'], section.split('</section>')[0])
            self.assertCountEqual([entry['A'], entry['B']], [str(self.clip), str(other)])
            clips = re.findall(r'data:audio/wav;base64,([^"]+)', section)
            self.assertEqual(len(clips), 2)
            for side, encoded in zip('AB', clips):
                data = base64.b64decode(encoded)
                self.assertNotIn(b'alternative.wav', data)
                with wave.open(io.BytesIO(data)) as actual, wave.open(entry[side]) as original:
                    self.assertEqual(actual.readframes(240), original.readframes(240))
        self.generate(*pair, expected=2)
        self.assertEqual(list(key_path.parent.glob('*.json')), [key_path])
        self.assertEqual(self.page.read_text(encoding='utf-8'), page)

    def test_pairs_require_two_files_and_cannot_mix_with_named_groups(self):
        self.generate('--pair', 'label', 'cue', self.clip, expected=2)
        self.generate('--pair', 'label', 'cue', self.clip, self.clip,
                      '--group', 'label', 'cue', self.clip, expected=2)
        self.assertFalse(self.page.exists())

    def test_pair_order_and_each_assignment_are_shuffled_separately(self):
        randomize = runpy.run_path(str(TOOL))['randomize']
        pairs = [('First', 'cue', 'first-1', 'first-2'), ('Second', 'cue', 'second-1', 'second-2')]
        # Reverse presentation order, then swap only the first displayed pair.
        moves = iter([True, True, False])
        with patch('secrets.SystemRandom') as rng:
            rng.return_value.shuffle.side_effect = lambda items: items.reverse() if next(moves) else None
            key = randomize(pairs)
            self.assertEqual(rng.return_value.shuffle.call_count, 3)
        self.assertEqual([(p['A'], p['B']) for p in key['pairs']],
                         [('second-2', 'second-1'), ('first-1', 'first-2')])


if __name__ == '__main__':
    unittest.main()
