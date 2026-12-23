"""Bundle short PCM WAVs into a standalone listening review, using only the standard library."""

import argparse
import base64
from html import escape
import io
import json
from pathlib import Path
import re
import secrets
from string import Template
import wave


def read_wav(path, remaining, blind):
    if not path.is_file():
        raise ValueError(f'Expected a WAV file: {path}')
    with path.open('rb') as source:
        data = source.read(remaining + 1)
    if len(data) > remaining:
        raise ValueError('Limit each review to 32 MiB of WAV files; use shorter excerpts')
    remaining -= len(data)
    try:
        with wave.open(io.BytesIO(data)) as audio:
            frames = audio.getnframes()
            size = frames * audio.getnchannels() * audio.getsampwidth()
            if not frames or not audio.getframerate() or size > len(data):
                raise ValueError('Empty or incomplete audio')
            pcm = audio.readframes(frames)
            if len(pcm) != size:
                raise ValueError('Incomplete audio')
            seconds = frames / audio.getframerate()
            if blind:
                # Rebuild a minimal WAV: ancillary chunks can reveal the source.
                buffer = io.BytesIO()
                with wave.open(buffer, 'wb') as out:
                    out.setparams(audio.getparams())
                    out.writeframes(pcm)
                data = buffer.getvalue()
    except (EOFError, wave.Error, ValueError, RuntimeError) as error:
        raise ValueError(f'Expected a complete PCM WAV: {path}') from error
    return base64.b64encode(data).decode('ascii'), seconds, remaining


def randomize(pairs):
    rng = secrets.SystemRandom()
    ordered = list(pairs)
    rng.shuffle(ordered)
    key = {'session': secrets.token_hex(16), 'pairs': []}
    for index, (label, cue, *files) in enumerate(ordered, 1):
        rng.shuffle(files)
        key['pairs'].append({'pair': index, 'label': label, 'focus': cue, 'A': files[0], 'B': files[1]})
    return key


def render(title, groups, session=''):
    remaining = 32 * 1024 * 1024
    count = 0
    sections = []
    for group in groups:
        if len(group) < 3 or not all(value.strip() for value in group):
            raise ValueError('Supply a nonempty label, listening cue and WAV files')
        label, cue, *files = group
        if session:
            count += 1
            label = f'Pair {count} · {label}'
        sections.append(f'<section><h2>{escape(label)}</h2><p class="cue">{escape(cue)}</p>')
        if session:
            sections.append('<article>')
        for index, file in enumerate(files):
            path = Path(file)
            encoded, seconds, remaining = read_wav(path, remaining, bool(session))
            if session:
                side = 'AB'[index]
                sections.append(f'''<div class="sample">
  <button data-side="{side}" aria-describedby="pair-{count}">Play {side}</button>
  <audio hidden preload="auto" src="data:audio/wav;base64,{encoded}"></audio></div>''')
                continue
            count += 1
            name = escape(path.name)
            sections.append(f'''<article aria-labelledby="clip-{count}">
  <div><h3 id="clip-{count}"><span>{count:02}</span> <b>{name}</b> <small>{seconds:.2f} s</small></h3>
    <audio controls preload="metadata" aria-label="Play {name}" src="data:audio/wav;base64,{encoded}"></audio>
  </div>
  <div><label>Verdict <select aria-label="Verdict for {name}">
    <option value="">No verdict</option><option>Sounds good</option><option>Needs work</option><option>Unsure</option>
  </select></label>
  <textarea rows="2" aria-label="Feedback for {name}" placeholder="What did you hear? Include a word or timestamp."></textarea></div>
</article>''')
        if session:
            sections.append(f'''<div class="vote"><label id="pair-{count}">Pair {count} · Preference
  <select><option value="">Skip</option><option>A</option><option>B</option>
  <option>No preference</option><option>Unsure</option></select></label>
  <textarea rows="2" aria-label="Notes for pair {count}" placeholder="What did you hear in A or B? Mention a word or timestamp."></textarea>
  <span role="status"></span></div></article>''')
        sections.append('</section>')
    template = Template(Path(__file__).with_suffix('.html').read_text(encoding='utf-8'))
    return template.substitute(title=escape(title), clips='\n'.join(sections), count=count, session=session,
                               units='pairs' if session else 'clips',
                               instructions=('Blind A/B · Listen to both samples. Each play starts from the beginning. '
                                             'Choose A, B, No preference or Unsure. Skip any pair you wish.' if session else
                                             'Play in any order. Choose a verdict or leave a note. Skip any clip you’re unsure about.'))


def write_new(path, text):
    with path.open('x', encoding='utf-8') as out:
        try:
            out.write(text)
            out.flush()
        except OSError:
            path.unlink()
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--name', required=True, help='Output name inside build-listening/, without .html')
    parser.add_argument('--title', default='Listening review')
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--group', action='append', nargs='+', metavar='TEXT',
                      help='"Group title" "What to listen for" FILE.wav [FILE.wav ...] (repeatable)')
    mode.add_argument('--pair', action='append', nargs=4, metavar=('LABEL', 'CUE', 'FILE1', 'FILE2'),
                      help='Blind A/B comparison with a neutral label and cue (repeatable)')
    args = parser.parse_args()
    if not re.fullmatch(r'[a-zA-Z0-9][a-zA-Z0-9_-]*', args.name):
        parser.error('Use a simple name with letters, numbers, underscores or hyphens')
    output = Path('build-listening') / (args.name + '.html')
    try:
        key = randomize(args.pair) if args.pair else None
        if key:
            groups = [(p['label'], p['focus'], p['A'], p['B']) for p in key['pairs']]
            page = render(args.title, groups, key['session'])
        else:
            page = render(args.title, args.group)
        output.parent.mkdir(exist_ok=True)
        if key:
            private = output.parent / 'keys' / (key['session'] + '.json')
            private.parent.mkdir(mode=0o700, exist_ok=True)
            write_new(private, json.dumps(key, indent=2, ensure_ascii=False) + '\n')
        try:
            write_new(output, page)
        except OSError:
            if key:
                private.unlink()
            raise
    except FileExistsError as error:
        parser.error(f'{error.filename} already exists; choose another --name')
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(output.resolve())


if __name__ == '__main__':
    main()
