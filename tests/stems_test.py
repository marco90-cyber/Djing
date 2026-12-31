"""Prova djing-stems: separa 15 secondi di musica e controlla il file che ne esce."""
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

from tone import RATE, samples

URL = "https://github.com/marco90-cyber/MLStems/releases/download/models-v1/"
exe = sys.argv[1]
folder = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(tempfile.mkdtemp())
for stem in ("vocals", "drums", "bass", "other"):
    target = folder / f"spleeter4_{stem}.onnx"
    if not target.exists():
        urllib.request.urlretrieve(URL + target.name, target)
work = Path(tempfile.mkdtemp())
music = samples(15)
(work / "brano.f32").write_bytes(music.tobytes())
for device in ("cpu", "auto"):
    out = work / f"{device}.flac"
    run = subprocess.run([exe, "--in", str(work / "brano.f32"), "--rate", str(RATE), "--out", str(out),
                          "--models", str(folder), "--model", "spleeter4", "--device", device],
                         capture_output=True, encoding="utf-8")
    print("\n".join(line for line in run.stdout.splitlines() if not line.startswith("PROGRESS")), run.stderr)
    if run.returncode or not out.exists():
        sys.exit(f"{device}: uscita {run.returncode}")
    # intestazione FLAC: frequenza, canali e campioni devono coincidere col brano
    info = int.from_bytes(out.read_bytes()[18:26], "big")
    rate, channels, frames = info >> 44, (info >> 41 & 7) + 1, info & (1 << 36) - 1
    print(device, rate, channels, frames, out.stat().st_size)
    if (rate, channels, frames) != (RATE, 8, len(music) // 2):
        sys.exit(f"{device}: file sbagliato")
print("stem ok")
