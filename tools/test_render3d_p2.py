"""Run with python -m unittest discover -s tools -p test_render3d_p2.py."""
import csv
import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import unittest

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

    def test_short_history(self):
        state = metrics.read(self.folder / "both-light-1920x1080-2x-10.json")["closed"]["state"]
        for count in (0, 2):
            with self.assertRaises(ValueError):
                metrics.validate_history(dict(state, accumulationSamples=count), "both", 1920, 1080)
