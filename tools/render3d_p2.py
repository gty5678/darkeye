"""Synthetic room and reproducible DVD comparisons. Pass a new output directory."""
import argparse
import itertools
import json
import math
import os
from pathlib import Path
import subprocess


def room(path):
    # Intersect panorama rays with the demo box. +Z is a checkerboard,
    # the side walls are red/blue. Raw RGBE, no exposure or display transfer.
    with path.open("wb") as f:
        f.write(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 256 +X 512\n")
        for y in range(256):
            theta = math.pi * (y + .5) / 256
            for x in range(512):
                phi = math.pi * ((x + .5) / 256 - 1)
                u = math.sin(theta) * math.cos(phi)
                v = math.cos(theta)
                w = math.sin(theta) * math.sin(phi)
                t = min(1 / abs(u), .6 / abs(v), (1 if w > 0 else .5) / abs(w))
                if abs(t * u) > .99999:
                    rgb = (214, 25, 18) if u < 0 else (18, 25, 214)
                elif t * w > .99999:
                    bright = (math.floor(6*t*u) + math.floor(6*t*v)) % 2
                    rgb = (210 if bright else 12,) * 3
                else:
                    rgb = (70, 70, 70)
                f.write(bytes((*rgb, 128)))


MODES = ("legacy", "probe", "progressive", "both")
COUNTS = (1, 10, 100, 500, 1000)


def manifest(full):
    configs = [(1, "720x1080", "dark"), (1.5, "1920x1080", "light"),
               (2, "1920x1080", "light"), (2, "3840x2160", "dark")]
    if full:
        configs = itertools.product([1, 1.5, 2], ["720x1080", "1920x1080", "3840x2160"], ["light", "dark"])
    return {(dpr, size, theme, count): ("closed",) if size == "720x1080" else ("closed", "open")
            for dpr, size, theme in configs for count in (COUNTS if full else [10])}


def unique_covers(out):
    from PIL import Image, ImageDraw
    import hashlib
    items, hashes = [], []
    for i in range(1000):
        path = out / f"unique-{i:04}.png"
        image = Image.new("RGB", (512, 320), (45, 70, 100))
        draw = ImageDraw.Draw(image)
        for bit in range(10):
            if (i + 1) & (1 << bit):
                draw.rectangle((bit*50, 20, bit*50+36, 300), fill=(225, 160, 60))
        image.save(path)
        hashes.append(hashlib.sha256(path.read_bytes()).hexdigest())
        items.append(dict(stableId=f"DVD-{i+1:04}", coverPath=path.name, title=f"DVD {i+1}"))
    for count in COUNTS:
        (out / f"items{count}.json").write_text(json.dumps(dict(items=items[:count])))
    (out / "coverage.json").write_text(json.dumps(dict(unique=len(set(hashes)), sha256=hashes)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--demo", type=Path)
    parser.add_argument("--full", action="store_true")
    parser.add_argument("--native-dpr", type=float, default=2)
    parser.add_argument("--unique", action="store_true")
    args = parser.parse_args()
    out = args.output
    out.mkdir(parents=True, exist_ok=False)
    hdr = out / "room.hdr"
    room(hdr)
    if args.unique:
        unique_covers(out)
    if not args.demo:
        return

    def dataset(count):
        return ["--items", out / f"items{count}.json"] if args.unique else []

    for mode in MODES:
        flags = ["--progressive"] if mode in ("progressive", "both") else []
        if mode in ("probe", "both"):
            flags += ["--probe-hdr", str(hdr)]
        with (out / (mode + ".log")).open("w") as log:
            def run(options, dpr=2):
                subprocess.run([args.demo.resolve(), *flags, *options], check=True,
                               stdout=log, stderr=subprocess.STDOUT, timeout=120,
                               env=dict(os.environ, QT_SCALE_FACTOR=str(dpr / args.native_dpr)))
            run([*dataset(1000), "--benchmark", out / (mode+".json"), "--resolution", "1920x1080",
                 "--benchmark-warmup-ms", "800", "--benchmark-round-ms", "1200",
                 "--benchmark-rounds", "2"])
            for (dpr, size, theme, count), poses in manifest(args.full).items():
                stem = out / f"{mode}-{theme}-{size}-{dpr}x-{count}"
                opened = [] if "open" not in poses else ["--screenshot", str(stem)+"-open.png"]
                run([*dataset(count), "--theme", theme, "--resolution", size, "--count", str(count),
                     *opened, "--screenshot-closed", str(stem)+"-closed.png",
                     "--p2-report", str(stem)+".json"], dpr)
                for pose, data in json.loads(Path(str(stem)+".json").read_text(encoding="utf8")).items():
                    state = data["state"]
                    print(stem, pose, state["accumulationSamples"], state["convergenceMs"], flush=True)


if __name__ == "__main__":
    main()
