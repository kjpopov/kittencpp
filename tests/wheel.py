"""Verify a platform wheel installed in a fresh environment without dependencies."""

import os
import subprocess
import sys
from importlib.metadata import distribution
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

import kittencpp

model, wheel = map(Path, sys.argv[1:])
mac = sys.platform == "darwin"
platform = "macosx_14_0_arm64" if mac else "manylinux_2_39_x86_64"
assert wheel.name.endswith(f"-py3-none-{platform}.whl"), wheel
package = Path(kittencpp.__file__).resolve().parent
assert package.is_relative_to(Path(sys.prefix).resolve()), package
metadata = distribution("kittencpp").metadata
assert metadata["License-Expression"] == "MIT OR Apache-2.0"
notices = {
    "LICENSE-MIT",
    "LICENSE-APACHE",
    "third-party/cpython/LICENSE.txt",
    "third-party/onnxruntime/LICENSE",
    "third-party/onnxruntime/ThirdPartyNotices.txt",
    "third-party/onnxruntime/Privacy.md",
    "third-party/md4c/LICENSE.md",
    "third-party/json-c/COPYING",
    "third-party/libzip/LICENSE",
    "third-party/zlib/LICENSE",
    "third-party/kitten_text_processing/LICENSE",
    "third-party/kitten_text_processing/LICENSE-SACREMOSES",
    "third-party/kitten_text_processing/NOTICE",
}
if not mac:
    notices.add("third-party/openssl/copyright")
assert set(metadata.get_all("License-File")) == notices
with ZipFile(wheel) as archive:
    assert not any(n.endswith((".onnx", ".npz", ".fst")) for n in archive.namelist())
    for notice in notices:
        name = f"kittencpp-{metadata['Version']}.dist-info/licenses/{notice}"
        assert archive.read(name).strip(), name
        assert (package.parent / name).read_bytes() == archive.read(name), name

if mac:
    for name in ("libkitten_c.dylib", "libonnxruntime.1.dylib"):
        lib = package / name
        subprocess.run(["codesign", "--verify", lib], check=True)
        commands = subprocess.check_output(["otool", "-l", lib], text=True)
        paths = [
            s.strip().split()[1] for s in commands.splitlines() if s.strip().startswith("path ")
        ]
        assert paths == ["@loader_path"], paths
        assert "minos 14.0" in commands, lib
else:
    links = subprocess.check_output(["ldd", package / "libkitten_c.so"], text=True)
    assert "not found" not in links, links
    for dep in ("libonnxruntime-", "libcrypto-"):
        line = next(s for s in links.splitlines() if s.strip().startswith(dep))
        assert Path(line.split()[2]).resolve().parent == package.parent / "kittencpp.libs", line

start = Path.cwd()
with TemporaryDirectory() as folder:
    # An account cache or a library in the launch directory must not be needed.
    os.chdir(folder)
    with kittencpp.Engine(f"@mini:{model}") as engine:
        assert engine.sample_rate == 24000 and len(engine.voices) == 11
        text = "🍏 Café. Pay **$12.50** now."
        recording = engine.speak(text, "eleanor")
        chunks = []
        engine.stream(text, "eleanor", chunks.append, resume_byte=text.encode().index(b"50"))
    os.chdir(start)
    assert max(recording.samples) > 0
    price = chunks[0].words[0]
    assert (price.text, price.begin_byte, price.end_byte, price.source) == (
        "$12.50",
        18,
        24,
        "generated",
    )
    assert price.begin_sample < price.end_sample <= len(chunks[0].samples)
print(f"Verified {wheel.name}: {len(notices)} notices, synthesis and resume")
