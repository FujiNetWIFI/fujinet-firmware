"""Generate SD media and a bootable sector check for the Classic Atari audio demo."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile
import wave


def marker_frames(rate, seconds):
    return [second * rate + millisecond * rate // 1000
            for second in range(seconds) for millisecond in (0, 213, 587)]


def write_wave(path, rate, channels, seconds):
    markers = set(marker_frames(rate, seconds))
    with wave.open(str(path), "wb") as output:
        output.setparams((channels, 2, rate, 0, "NONE", ""))
        for first in range(0, rate * seconds, 4096):
            samples = []
            for frame in range(first, min(first + 4096, rate * seconds)):
                within = frame % rate
                segment = within * 1000 // rate
                for channel in range(channels):
                    frequency = (330, 520, 740)[min(2, segment // 300)] + 170 * channel
                    silent = 300 <= segment < 380 or 760 <= segment < 840
                    sample = (26000 - 4000 * channel if frame in markers else
                              0 if silent else
                              round(16000 * math.sin(math.tau * frequency * within / rate)))
                    samples.append(sample)
            output.writeframesraw(struct.pack(f"<{len(samples)}h", *samples))


def make_atr(path):
    source = Path(__file__).with_name("atari-timed-sio.s")
    with tempfile.TemporaryDirectory() as directory:
        directory = Path(directory)
        config = directory / "boot.cfg"
        config.write_text(
            'MEMORY { BOOT: start = $2000, size = $0180, file = %O, fill = yes; }\n'
            'SEGMENTS { CODE: load = BOOT, type = rw; }\n', encoding="ascii"
        )
        obj = directory / "boot.o"
        boot = directory / "boot.bin"
        subprocess.run(["ca65", str(source), "-o", str(obj)], check=True)
        subprocess.run(["ld65", "-C", str(config), str(obj), "-o", str(boot)], check=True)
        boot_sectors = boot.read_bytes()
    if len(boot_sectors) != 3 * 128 or boot_sectors[:4] != b"\x00\x03\x00\x20":
        raise ValueError("Unexpected Atari boot header")
    sectors = 720
    with path.open("wb") as output:
        output.write(struct.pack("<HHH10x", 0x0296, sectors * 8, 128))
        output.write(boot_sectors)
        for sector in range(4, sectors + 1):
            output.write(bytes(index ^ (sector & 255) for index in range(128)))


def generate(sd_root):
    sd_root = Path(sd_root)
    directory = sd_root / "audio"
    directory.mkdir(parents=True)
    manifest = {
        "version": 2,
        "time_unit": "microseconds",
        "boundary_rounding": "floor from each native segment anchor",
        "marker_level": [26000, 22000],
        "silent_intervals_ms_per_second": [[300, 380], [760, 840]],
        "fixtures": {},
        "disk": {"path": "TIMEDSIO.ATR", "sector_bytes": 128, "read_first": 16, "read_last": 255,
                 "byte_pattern": "sector XOR byte index", "counter_display": "hexadecimal"},
    }
    for name, rate, channels, seconds in (
        ("timed16.wav", 16000, 1, 4),
        ("timed19608.wav", 19608, 1, 4),
        ("timed22050.wav", 22050, 1, 4),
        ("timed32.wav", 32000, 1, 4),
        ("timed441.wav", 44100, 1, 4),
        ("timed441s.wav", 44100, 2, 4),
        ("timed48.wav", 48000, 1, 4),
        ("timed-long.wav", 44100, 1, 40),
    ):
        write_wave(directory / name, rate, channels, seconds)
        manifest["fixtures"][f"audio/{name}"] = {
            "rate": rate,
            "channels": channels,
            "frames": rate * seconds,
            "markers": [{"native_frame": frame, "transport_us": frame * 1000000 // rate}
                        for frame in marker_frames(rate, seconds)],
        }
    subprocess.run(
        ["ffmpeg", "-v", "error", "-y", "-i", str(directory / "timed441s.wav"),
         "-c:a", "libmp3lame", "-b:a", "128k", str(directory / "timed.mp3")], check=True
    )
    manifest["fixtures"]["audio/timed.mp3"] = {"use": "ordinary playback regression"}
    make_atr(sd_root / "TIMEDSIO.ATR")
    (sd_root / "TIMED-MANIFEST.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    paths = sorted([*manifest["fixtures"], "TIMEDSIO.ATR", "TIMED-MANIFEST.json"])
    (sd_root / "TIMED-SHA256SUMS").write_text(
        "".join(f"{hashlib.sha256((sd_root / path).read_bytes()).hexdigest()}  {path}\n" for path in paths),
        encoding="ascii",
    )

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="staging directory for the SD card files")
    args = parser.parse_args()
    try:
        generate(args.output)
    except (OSError, subprocess.CalledProcessError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
