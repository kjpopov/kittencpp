"""Generate a sorted C++ lookup table for Markdown character references."""

from html.entities import html5
from pathlib import Path
import sys


def entries():
    for name, text in sorted(html5.items()):
        if name.endswith(";"):
            encoded = "".join(f"\\x{byte:02x}" for byte in text.encode("utf-8"))
            yield f'    {{"&{name}", "{encoded}"}},\n'


Path(sys.argv[1]).write_text("".join(entries()), encoding="ascii")
