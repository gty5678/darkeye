"""Summarize P2 captures (requires NumPy and Pillow). No GPU estimates."""
import argparse
import csv
import json
from pathlib import Path
import hashlib
import math
import numpy as np
from PIL import Image, ImageChops, ImageStat

from render3d_p2 import MODES, COUNTS, manifest


def read(path):
    def distinct(pairs):
        if len(dict(pairs)) != len(pairs):
            raise ValueError(f"Duplicate key in {path}")
        return dict(pairs)
    return json.loads(path.read_text(encoding="utf8"), object_pairs_hook=distinct)


def validate_pair(data, reference, mode):
    keys = ("build", "backend", "deviceId", "deviceName", "driverVersion", "architecture",
            "qtVersion", "theme", "dpr", "pixelWidth", "pixelHeight", "motionLevel",
            "shellPreset", "covers")
    def lighting(d):
        return {k: v for k, v in d["lighting"].items() if k not in ("probeId", "probeRequested")}

    if (any(data[k] != reference[k] for k in keys) or data["samples"] != 4
            or lighting(data) != lighting(reference)
            or data["lighting"]["probeRequested"] != (mode in ("probe", "both"))):
        raise ValueError(f"Mismatched configuration for {mode}")


def validate_history(state, mode, width, height):
    enabled = mode in ("progressive", "both")
    size = width * height * 16
    budget = enabled and size > 32 * 1024**2
    active = enabled and not budget
    if (state["progressive"] != enabled or state["historyBytes"] != (size if active else 0)
            or state["accumulationSamples"] != (8 if active else 0)
            or (state["resetReason"] == "budget") != budget
            or state["resetReason"] in ("deadline", "allocation", "error")
            or (active and not 0 < state["convergenceMs"] <= 750)):
        raise ValueError(f"Invalid history for {mode} {width}x{height}")


def expected_files(full):
    return {f"{mode}-{theme}-{size}-{dpr}x-{count}": poses
            for mode in MODES for (dpr, size, theme, count), poses in manifest(full).items()}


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


def check_covers(folder, data, count):
    hashes = [c["sha256"] for c in data["covers"] if c["exists"]]
    coverage = folder / "coverage.json"
    if coverage.exists():
        expected = read(coverage)["sha256"]
        if len(expected) != 1000 or len(set(expected)) != 1000 or hashes != expected[:count]:
            raise ValueError("Unique cover fixture mismatch")
    elif len(set(hashes)) != min(count, 8) or len(hashes) != min(count, 8):
        raise ValueError("Repeated cover fixture mismatch")


def benchmark(folder, expected_commit=None):
    reference = read(folder / "legacy.json")
    if expected_commit is not None and (len(expected_commit) != 40 or
                                        any(c not in "0123456789abcdef" for c in expected_commit)):
        raise ValueError("Expected a full lowercase Git SHA")
    commit = expected_commit
    for mode in MODES:
        report = read(folder / (mode + ".json"))
        validate_pair(report, reference, mode)
        check_covers(folder, report, 1000)
        end = report["metadataAtEnd"]
        validate_pair(end, report, mode)
        if (end["state"]["progressive"] != (mode in ("progressive", "both"))
                or bool(end["state"]["probeBytes"]) != (mode in ("probe", "both"))
                or end["state"]["itemCount"] != 1000 or report["theme"] != "light"
                or (report["pixelWidth"], report["pixelHeight"], report["dpr"]) != (1920, 1080, 2)
                or report["scene"] != reference["scene"]
                or report["benchmarkConfig"] != dict(roundMs=1200, rounds=2, warmupMs=800)
                or sorted(r["totalDvdCount"] for r in report["measurements"]) != list(COUNTS)):
            raise ValueError(f"Incomplete benchmark for {mode}")
        build = report["build"]
        commit = commit or build["commit"]
        if not report["passed"] or build["dirty"] or build["commit"] != commit:
            raise ValueError(f"Invalid run or mixed build for {mode}")
        for row in report["measurements"]:
            if (not row["valid"] or [r["round"] for r in row["rounds"]] != [0, 1]
                    or not all(r["valid"] for r in row["rounds"])
                    or (row["pixelWidth"], row["pixelHeight"], row["dpr"], row["samples"]) != (1920, 1080, 2, 4)
                    or any(not math.isfinite(row[k]) or row[k] <= 0
                           for k in ("p95CpuSubmissionMs", "p95FrameIntervalMs"))):
                raise ValueError(f"Invalid measurement for {mode}")
            native = [r.get("metalCommandBuffer", {}) for r in row["rounds"]]
            times = [t for r in native for t in r.get("completedMs", [])]
            valid = report["backend"] == "Metal" and all(
                max(20, .95*r.get("submitted", 0)) <= len(r.get("completedMs", [])) <= r.get("submitted", 0)
                for r in native) and all(math.isfinite(t) and t > 0 for t in times)
            yield dict(commit=commit, mode=mode,
                       **{k: row[k] for k in ("totalDvdCount", "pixelWidth", "pixelHeight", "dpr",
                                              "p95CpuSubmissionMs", "p95FrameIntervalMs", "drawCalls",
                                              "sourceTextureBytes", "textureEstimateBytes")},
                       metalSamples=len(times),
                       p95MetalMs=np.percentile(times, 95, method="inverted_cdf") if valid else None)


def captures(folder, full=False):
    base = read(folder / "legacy.json")
    commit = base["build"]["commit"]
    manifest_files = expected_files(full)
    if {p.stem for p in folder.glob("*-*-*.json")} != set(manifest_files):
        raise ValueError("Incomplete or unexpected capture manifest")
    for path in sorted(folder.glob("*-*-*.json")):
        mode, theme, size, scale, count = path.stem.split("-")
        width, height = map(int, size.split("x"))
        poses = read(path)
        if set(poses) != set(manifest_files[path.stem]):
            raise ValueError(f"Unexpected poses for {path}")
        legacy = read(path.with_name("legacy-" + path.name.split("-", 1)[1]))
        for pose, data in poses.items():
            state = data["state"]
            ref = legacy[pose]
            validate_pair(data, ref, mode)
            check_covers(folder, data, int(count))
            validate_history(state, mode, width, height)
            if (data["theme"] != theme or data["camera"] != ref["camera"]
                    or data["environment"] != ref["environment"]
                    or state["selectedId"] != ref["state"]["selectedId"]
                    or state["canExpand"] != ("open" in poses)
                    or any(data[k] != base[k] for k in ("backend", "build", "deviceName", "qtVersion"))):
                raise ValueError(f"Unpaired scene for {path}")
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
    parser.add_argument("--full", action="store_true")
    parser.add_argument("--commit", required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    summary = args.output / "summary.json"
    summary.write_text(json.dumps(dict(status="failed")))
    (args.output / "edges.json").write_text(json.dumps(edges(args.edges), indent=2) + "\n")
    bench = list(benchmark(args.matrix, args.commit))
    images = list(captures(args.matrix, args.full))
    for name, rows in [("benchmark", bench), ("captures", images)]:
        with (args.output / (name + ".csv")).open("w", newline="") as f:
            writer = csv.DictWriter(f, rows[0].keys(), lineterminator="\n")
            writer.writeheader()
            writer.writerows(rows)
    slow = [r["file"] for r in images if r["convergenceMs"] > 450]
    cpu = {(r["mode"], r["totalDvdCount"]): r["p95CpuSubmissionMs"] for r in bench}
    regressions = [(mode, n) for mode, base in (("progressive", "legacy"), ("both", "probe"))
                   for n in COUNTS if cpu[mode, n] > 1.05 * cpu[base, n]]
    summary.write_text(json.dumps(dict(status="failed" if slow or regressions else "unverified",
        dataset="unique" if (args.matrix / "coverage.json").exists() else "repeated",
        commit=args.commit, captures=len(images), over450ms=slow, cpuOver5Percent=regressions,
        backend=read(args.matrix / "legacy.json")["backend"],
        missingMetalRows=sum(r["p95MetalMs"] is None for r in bench),
        probePassMs=None, staticBlendMs=None, progressiveInteractionGpuDeltaMs=None), indent=2))


if __name__ == "__main__":
    main()
