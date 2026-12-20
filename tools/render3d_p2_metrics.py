"""Summarize P2 captures (requires NumPy and Pillow). No GPU estimates."""
import argparse
import csv
import json
from pathlib import Path
import hashlib

import numpy as np
from PIL import Image, ImageChops, ImageStat


def rgb(path):
    with Image.open(path) as image:
        return np.asarray(image.convert("RGB"), dtype=np.float64)


def linear(path):
    c = rgb(path) / 255
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def edges(folder):
    ref = linear(folder / "reference.png").reshape(320, 4, 480, 4, 3).mean((1, 3))
    mask = (ref[:, :, 0] > .02) & (ref[:, :, 0] < .99)

    def rmse(name):
        return np.sqrt(np.mean((linear(folder / name)[mask] - ref[mask]) ** 2))

    baseline, refined = rmse("baseline.png"), rmse("refined.png")
    return dict(pixels=int(mask.sum()), baseline=baseline, refined=refined,
                improvement=1 - refined / baseline)


def benchmark(folder):
    commit = None
    for mode in ("legacy", "probe", "progressive", "both"):
        report = json.loads((folder / (mode + ".json")).read_text())
        build = report["build"]
        commit = commit or build["commit"]
        if not report["passed"] or build["dirty"] or build["commit"] != commit:
            raise ValueError(f"Invalid run or mixed build for {mode}")
        for row in report["measurements"]:
            native = [r.get("metalCommandBuffer", {}) for r in row["rounds"]]
            times = [t for r in native for t in r.get("completedMs", [])]
            valid = all(len(r.get("completedMs", [])) >= max(20, .95*r.get("submitted", 0))
                        for r in native)
            yield dict(commit=commit, mode=mode,
                       **{k: row[k] for k in ("totalDvdCount", "pixelWidth", "pixelHeight", "dpr",
                                              "p95CpuSubmissionMs", "p95FrameIntervalMs", "drawCalls",
                                              "sourceTextureBytes", "textureEstimateBytes")},
                       metalSamples=len(times),
                       p95MetalMs=np.percentile(times, 95, method="inverted_cdf") if valid else None)


def captures(folder):
    commit = json.loads((folder / "legacy.json").read_text())["build"]["commit"]
    for path in sorted(folder.glob("*-*-*.json")):
        mode, theme, size, scale, count = path.stem.split("-")
        width, height = map(int, size.split("x"))
        for pose, data in json.loads(path.read_text()).items():
            state = data["state"]
            image = path.with_name(f"{path.stem}-{pose}.png")
            reference = image.with_name("legacy-" + image.name.split("-", 1)[1])
            if (data["build"]["dirty"] or data["build"]["commit"] != commit
                    or data["dpr"] != float(scale[:-1]) or state["itemCount"] != int(count)
                    or state["expanded"] != (pose == "open") or state["pendingCovers"]
                    or (data["pixelWidth"], data["pixelHeight"]) != (width, height)
                    or bool(state["probeBytes"]) != (mode in ("probe", "both"))):
                raise ValueError(f"Unexpected scene or build for {image}")
            with Image.open(image) as actual, Image.open(reference) as expected:
                if actual.size != expected.size or actual.size != (width, height):
                    raise ValueError(f"Unexpected size for {image}")
                diff = ImageStat.Stat(ImageChops.difference(actual.convert("RGB"), expected.convert("RGB")))
            contrast = None
            if image.name.endswith("-light-1920x1080-2x-10-closed.png"):
                title = linear(image)[405:650, 1180:1510] @ np.array([.2126, .7152, .0722])
                contrast = title.std() / title.mean()
            yield dict(file=image.name, sha256=hashlib.sha256(image.read_bytes()).hexdigest(),
                       titleRmsContrast=contrast, backend=data["backend"], dpr=data["dpr"],
                       **{k: state[k] for k in ("itemCount", "probeBytes", "historyBytes",
                                                "accumulationSamples", "convergenceMs", "resetReason",
                                                "drawCalls", "sourceTextureBytes", "textureEstimateBytes")},
                       meanAbsCode=sum(diff.mean)/3, maxAbsCode=max(high for _, high in diff.extrema))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("matrix", type=Path)
    parser.add_argument("edges", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "edges.json").write_text(json.dumps(edges(args.edges), indent=2) + "\n")
    for name, generator in [("benchmark", benchmark), ("captures", captures)]:
        rows = list(generator(args.matrix))
        with (args.output / (name + ".csv")).open("w", newline="") as f:
            writer = csv.DictWriter(f, rows[0].keys(), lineterminator="\n")
            writer.writeheader()
            writer.writerows(rows)


if __name__ == "__main__":
    main()
