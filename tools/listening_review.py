"""Bundle short PCM WAVs into a standalone listening review, using only the standard library."""

import argparse
import base64
from html import escape
import io
from pathlib import Path
import re
from string import Template
import wave


def render(title, groups):
    remaining = 32 * 1024 * 1024
    count = 0
    sections = []
    for group in groups:
        if len(group) < 3 or not all(value.strip() for value in group):
            raise ValueError('Each --group needs a label, listening cue and at least one WAV')
        label, cue, *files = group
        sections.append(f'<section><h2>{escape(label)}</h2><p class="cue">{escape(cue)}</p>')
        for file in files:
            path = Path(file)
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
                    if not frames or not audio.getframerate() or size > len(data) or len(audio.readframes(frames)) != size:
                        raise ValueError('Empty or incomplete audio')
                    seconds = frames / audio.getframerate()
            # wave raises RuntimeError when a chunk extends past its RIFF container.
            except (EOFError, wave.Error, ValueError, RuntimeError) as error:
                raise ValueError(f'Expected a complete PCM WAV: {path}') from error
            count += 1
            name = escape(path.name)
            encoded = base64.b64encode(data).decode('ascii')
            sections.append(f'''<article aria-labelledby="clip-{count}">
  <div><h3 id="clip-{count}"><span>{count:02}</span> <b>{name}</b> <small>{seconds:.2f} s</small></h3>
    <audio controls preload="metadata" aria-label="Play {name}" src="data:audio/wav;base64,{encoded}"></audio>
  </div>
  <div><label>Verdict <select aria-label="Verdict for {name}">
    <option value="">No verdict</option><option>Sounds good</option><option>Needs work</option><option>Unsure</option>
  </select></label>
  <textarea rows="2" aria-label="Feedback for {name}" placeholder="What did you hear? Include a word or timestamp."></textarea></div>
</article>''')
        sections.append('</section>')
    template = Template(Path(__file__).with_suffix('.html').read_text(encoding='utf-8'))
    return template.substitute(title=escape(title), clips='\n'.join(sections), count=count)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--name', required=True, help='Output name inside build-listening/, without .html')
    parser.add_argument('--title', default='Listening review')
    parser.add_argument('--group', required=True, action='append', nargs='+', metavar='TEXT',
                        help='"Group title" "What to listen for" FILE.wav [FILE.wav ...] (repeatable)')
    args = parser.parse_args()
    if not re.fullmatch(r'[a-zA-Z0-9][a-zA-Z0-9_-]*', args.name):
        parser.error('Use a simple name with letters, numbers, underscores or hyphens')
    output = Path('build-listening') / (args.name + '.html')
    try:
        page = render(args.title, args.group)
        output.parent.mkdir(exist_ok=True)
        with output.open('x', encoding='utf-8') as out:
            out.write(page)
    except FileExistsError:
        parser.error(f'{output} already exists; choose another --name')
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(output.resolve())


if __name__ == '__main__':
    main()
