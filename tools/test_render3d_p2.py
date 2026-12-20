"""Run with python -m unittest discover -s tools -p test_render3d_p2.py."""
import csv
import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import unittest
import zipfile

import render3d_p2_metrics as metrics

ARCHIVE = Path(__file__).resolve().parents[1] / "docs/render3d-p2"


class Acceptance(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        for path in ARCHIVE.glob("*.json"):
            shutil.copy(path, self.folder)

    def mutate(self, name, change):
        path = self.folder / name
        data = metrics.read(path)
        change(data)
        path.write_text(json.dumps(data), encoding="utf8")

    def test_matrix_index_and_representatives(self):
        expected = {f"{stem}-{pose}.png" for stem, poses in metrics.expected_files(True).items()
                    for pose in poses}
        with (ARCHIVE / "matrix.csv").open() as f:
            rows = list(csv.DictReader(f))
        self.assertEqual(len(rows), 600)
        self.assertEqual(expected, {r["file"] for r in rows})
        checked = 0
        for row in rows:
            path = ARCHIVE / row["file"]
            mode, _, size, *_ = path.name.split("-")
            state = dict(row, progressive=mode in ("progressive", "both"))
            for k in ("historyBytes", "accumulationSamples", "convergenceMs"):
                state[k] = int(row[k])
            metrics.validate_history(state, mode, *map(int, size.split("x")))
            if path.exists():
                self.assertEqual(hashlib.sha256(path.read_bytes()).hexdigest(), row["sha256"])
                checked += 1
        self.assertEqual(checked, 12)
        with self.assertRaises(ValueError):
            list(metrics.captures(self.folder, True))

    def test_metal(self):
        rows = list(metrics.benchmark(self.folder))
        with (ARCHIVE / "benchmark.csv").open() as f:
            expected = list(csv.DictReader(f))
        self.assertEqual(len(rows), 20)
        self.assertEqual([float(r["p95MetalMs"]) for r in expected], [r["p95MetalMs"] for r in rows])
        self.mutate("legacy.json", lambda d: d["measurements"][0]["rounds"][0]["metalCommandBuffer"].update(completedMs=[]))
        self.assertIsNone(next(metrics.benchmark(self.folder))["p95MetalMs"])

    def test_bad_benchmark(self):
        with self.assertRaises(ValueError):
            list(metrics.benchmark(self.folder, "0"*40))
        for mode in metrics.MODES:
            self.mutate(mode+".json", lambda d: d.update(measurements=d["measurements"][:1]))
        with self.assertRaises(ValueError):
            list(metrics.benchmark(self.folder))

    def test_missing_pose(self):
        self.mutate("both-dark-3840x2160-2x-10.json", lambda d: d.pop("open"))
        with self.assertRaisesRegex(ValueError, "poses"):
            list(metrics.captures(self.folder))

    def test_mixed_backend(self):
        self.mutate("both-dark-3840x2160-2x-10.json", lambda d: d["closed"].update(backend="D3D11"))
        with self.assertRaisesRegex(ValueError, "configuration"):
            list(metrics.captures(self.folder))

    def test_duplicate_keys(self):
        path = self.folder / "legacy.json"
        path.write_text('{"passed":false,"passed":true}')
        with self.assertRaisesRegex(ValueError, "Duplicate key"):
            list(metrics.benchmark(self.folder))

    def test_switch_and_sample_count(self):
        self.mutate("progressive.json", lambda d: d["metadataAtEnd"]["state"].update(progressive=False))
        with self.assertRaisesRegex(ValueError, "progressive"):
            list(metrics.benchmark(self.folder))
        self.mutate("both-dark-3840x2160-2x-10.json", lambda d: d["closed"].update(samples=1))
        with self.assertRaisesRegex(ValueError, "configuration"):
            list(metrics.captures(self.folder))

    def test_windows_full_index(self):
        folder = ARCHIVE / "windows/full"
        summary = metrics.read(folder / "summary.json")
        with (folder / "captures.csv").open() as f:
            rows = {row["file"]: row for row in csv.DictReader(f)}
        expected = metrics.expected_files(True)
        self.assertEqual(len(rows), 600)
        self.assertEqual(sum(r["resetReason"] == "budget" for r in rows.values()), 120)
        self.assertEqual(sum(r["accumulationSamples"] == "8" for r in rows.values()), 180)
        with zipfile.ZipFile(folder / "reports.zip") as reports:
            for stem, poses in expected.items():
                data = json.loads(reports.read(stem + ".json"))
                self.assertEqual(set(data), set(poses))
                for pose, report in data.items():
                    self.assertEqual(report["build"]["commit"], summary["commit"])
                    row = rows[f"{stem}-{pose}.png"]
                    self.assertEqual(row["backend"], report["backend"])
                    state = report["state"]
                    metrics.validate_history(state, stem.split("-")[0],
                                             report["pixelWidth"], report["pixelHeight"])
                    for key in ("historyBytes", "accumulationSamples", "convergenceMs", "resetReason"):
                        self.assertEqual(row[key], str(state[key]))
        images = list(folder.glob("*.png"))
        self.assertEqual(len(images), 12)
        for image in images:
            self.assertEqual(hashlib.sha256(image.read_bytes()).hexdigest(), rows[image.name]["sha256"])

    def test_windows_smoke_evidence(self):
        for dataset in ("repeated", "unique"):
            folder = ARCHIVE / "windows" / dataset
            summary = metrics.read(folder / "summary.json")
            rows = list(metrics.benchmark(folder, summary["commit"]))
            self.assertEqual(len(rows), 20)
            self.assertTrue(all(row["p95MetalMs"] is None for row in rows))
            self.assertNotEqual(summary["status"], "passed")
            with (folder / "captures.csv").open() as f:
                captures = list(csv.DictReader(f))
            self.assertEqual(len(captures), 28)
            checked = 0
            for row in captures:
                image = folder / row["file"]
                stem, pose = image.stem.rsplit("-", 1)
                data = metrics.read(folder / (stem + ".json"))[pose]
                mode = stem.split("-")[0]
                metrics.validate_history(data["state"], mode, data["pixelWidth"], data["pixelHeight"])
                metrics.check_covers(folder, data, 10)
                if image.exists():
                    self.assertEqual(hashlib.sha256(image.read_bytes()).hexdigest(), row["sha256"])
                    checked += 1
            self.assertEqual(checked, 12)

    def test_short_history(self):
        state = metrics.read(self.folder / "both-light-1920x1080-2x-10.json")["closed"]["state"]
        for count in (0, 2):
            with self.assertRaises(ValueError):
                metrics.validate_history(dict(state, accumulationSamples=count), "both", 1920, 1080)
