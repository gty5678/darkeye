import copy
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qrhi3d_performance_report as report


def round_row(frame_p95_cpu=5.0, frames=180):
    return {
        "round": 0,
        "databaseIndex": 100,
        "durationSeconds": 10.0,
        "frameSubmissions": frames,
        "frameSubmissionHz": frames / 10.0,
        "interactionStepSamples": 600,
        "frameIntervalSamples": frames - 1,
        "cpuSubmissionSamples": frames,
        "p50InteractionStepMs": 16.6,
        "p95InteractionStepMs": 17.0,
        "p50FrameIntervalMs": 16.6,
        "p95FrameIntervalMs": 17.0,
        "p50CpuSubmissionMs": frame_p95_cpu / 1.2,
        "p95CpuSubmissionMs": frame_p95_cpu,
        "processCpuSeconds": 5.0,
        "valid": True,
        "invalidReasons": [],
    }


def row(count=100, frame_p95_cpu=5.0, frames_per_round=180, rounds=3):
    round_list = []
    for index in range(rounds):
        item = round_row(frame_p95_cpu, frames_per_round)
        item["round"] = index
        round_list.append(item)
    frames = frames_per_round * rounds
    duration = 10.0 * rounds
    return {
        "totalDvdCount": count,
        "pixelWidth": 2560,
        "pixelHeight": 1440,
        "dpr": 2,
        "samples": 4,
        "frameSubmissions": frames,
        "frameSubmissionHz": frames / duration,
        "interactionStepSamples": 600 * rounds,
        "frameIntervalSamples": (frames_per_round - 1) * rounds,
        "cpuSubmissionSamples": frames,
        "p50InteractionStepMs": 16.6,
        "p95InteractionStepMs": 17.0,
        "p50FrameIntervalMs": 16.6,
        "p95FrameIntervalMs": 17.0,
        "p50CpuSubmissionMs": frame_p95_cpu / 1.2,
        "p95CpuSubmissionMs": frame_p95_cpu,
        "processCpuSeconds": 15.0,
        "drawCalls": 407,
        "textureEstimateBytes": 70 * 1048576,
        "sourceTextureBytes": 20 * 1048576,
        "shadowWorldTexel": 0.0,
        "shadowLightWidth": 0.0,
        "shadowLightHeight": 0.0,
        "shadowDepthRange": 0.0,
        "rounds": round_list,
        "valid": True,
        "invalidReasons": [],
        "gpuTimeMs": None,
        "gpuMemoryBytes": None,
    }


def document(commit="aaaa", rows=None):
    covers = [{"name": "cover-0.png", "sha256": "abc", "exists": True}]
    return {
        "schemaVersion": 2,
        "kind": "render3d-p0-benchmark",
        "baselineSha": commit,
        "gitCommit": commit,
        "build": {
            "commit": commit,
            "dirty": False,
            "patchSummary": "clean",
            "source": "build-time git rev-parse HEAD + git status/diff",
            "executableSourceRoot": "/tmp/worktree",
        },
        "qtVersion": "6.12.0",
        "os": "macOS",
        "kernel": "25.0",
        "architecture": "arm64",
        "backend": "Metal",
        "deviceName": "Apple M6",
        "deviceId": "1",
        "vendorId": "2",
        "deviceType": "integrated",
        "driverVersion": None,
        "driverVersionUnavailableReason": "not exposed",
        "pixelWidth": 2560,
        "pixelHeight": 1440,
        "logicalWidth": 1280,
        "logicalHeight": 720,
        "requestedPhysicalWidth": 1280,
        "requestedPhysicalHeight": 720,
        "dpr": 2.0,
        "samples": 4,
        "theme": "light",
        "environment": "lebombo_1k.hdr",
        "environmentPreset": "legacy",
        "motionLevel": "full",
        "shellPreset": "original",
        "lighting": {
            "hdrBackground": True, "ibl": True, "ao": True, "shadows": False,
            "toneMapping": True, "exposure": 1.0, "environmentIntensity": 0.86,
            "environmentRotation": 155.0, "environment": "lebombo_1k.hdr",
            "environmentPreset": "legacy", "debugView": "off",
            "aoDepthAwareUpsampling": False, "legacyShadowBias": False,
        },
        "scene": {
            "kind": "dvd-shelf-benchmark", "pose": "fixed-camera-indexed-shelf",
            "datasetDigest": "digest", "camera": {"yaw": 0.0, "pitch": 0.0},
            "coverCount": 1, "theme": "light", "motionLevel": "full",
        },
        "covers": covers,
        "benchmarkConfig": {"warmupMs": 2000, "roundMs": 10000, "rounds": 3},
        "measurements": rows if rows is not None else [row()],
        "gpuTimeMs": None,
        "gpuMemoryBytes": None,
        "gpuTimeUnavailableReason": "unsupported",
        "gpuMemoryUnavailableReason": "unsupported",
        "gpuFeatureStatus": {
            "backendSource": "QRhi::backendName()",
            "deviceSource": "QRhi::driverInfo()",
            "timestampQuerySource": None,
            "driverMemorySource": None,
        },
    }


class PerformanceReportTest(unittest.TestCase):
    def test_mixed_backend_msaa_sampling_and_switches_are_not_comparable(self):
        old = document("old")
        new = document("new")
        new["backend"] = "D3D11"
        new["deviceName"] = "Other GPU"
        new["samples"] = 1
        new["benchmarkConfig"] = {"warmupMs": 100, "roundMs": 100, "rounds": 1}
        new["measurements"] = [row(frame_p95_cpu=4.0, frames_per_round=6, rounds=1)]
        new["measurements"][0]["samples"] = 1
        new["lighting"]["ao"] = False
        analysis = report.analyze(old, new)
        self.assertFalse(analysis["comparable"])
        text = report.render_report(old, new, analysis)
        self.assertNotIn("## 护栏对比", text)
        self.assertIn("## 护栏未计算", text)
        self.assertIn("backend", text)
        self.assertIn("samples", text)

    def test_same_configuration_positive_control_calculates_minus_20_percent(self):
        old = document("old")
        new = document("new")
        new["measurements"] = [row(frame_p95_cpu=4.0)]
        analysis = report.analyze(old, new)
        self.assertTrue(analysis["comparable"], analysis["issues"])
        text = report.render_report(old, new, analysis)
        self.assertIn("## 护栏对比", text)
        self.assertIn("-20.0%", text)

    def test_empty_measurements_do_not_crash_or_guardrail(self):
        old = document("old", rows=[])
        new = document("new", rows=[])
        analysis = report.analyze(old, new)
        self.assertFalse(analysis["comparable"])
        self.assertIn("empty_measurements", " ".join(analysis["issues"]))
        report.render_report(old, new, analysis)

    def test_duplicate_and_disjoint_counts_are_rejected(self):
        old = document("old", rows=[row(100), row(100)])
        new = document("new", rows=[row(100)])
        analysis = report.analyze(old, new)
        self.assertFalse(analysis["comparable"])
        self.assertTrue(any("duplicate" in issue or "重复" in issue for issue in analysis["issues"]))

        old = document("old", rows=[row(100)])
        new = document("new", rows=[row(500)])
        analysis = report.analyze(old, new)
        self.assertFalse(analysis["comparable"])
        self.assertTrue(any("不相交" in issue for issue in analysis["issues"]))

    def test_missing_fields_and_zero_submissions_block_guardrail(self):
        old = document("old")
        new = document("new")
        del new["deviceName"]
        del new["measurements"][0]["p95CpuSubmissionMs"]
        analysis = report.analyze(old, new)
        self.assertFalse(analysis["comparable"])
        text = report.render_report(old, new, analysis)
        self.assertIn("—（缺失）", text)
        self.assertNotIn("| 0.00 |", text)

        old = document("old")
        new = document("new")
        new["measurements"] = [row(frames_per_round=0)]
        new["measurements"][0]["frameSubmissions"] = 0
        new["measurements"][0]["frameSubmissionHz"] = 0.0
        for item in new["measurements"][0]["rounds"]:
            item["frameSubmissions"] = 0
            item["frameSubmissionHz"] = 0.0
        analysis = report.analyze(old, new)
        self.assertFalse(analysis["comparable"])
        self.assertTrue(any("frame_submissions" in issue for issue in analysis["issues"]))

    def test_null_percentiles_are_displayed_as_missing_not_zero(self):
        old = document("old")
        new = document("new")
        new["measurements"] = [row()]
        new["measurements"][0]["p95CpuSubmissionMs"] = None
        analysis = report.analyze(old, new)
        text = report.render_report(old, new, analysis)
        self.assertIn("—（缺失）", text)
        self.assertFalse(analysis["comparable"])

    def test_legacy_schema_still_renders_side_by_side(self):
        old = {
            "schemaVersion": 1,
            "backend": "Metal",
            "measurements": [{
                "totalDvdCount": 100, "sceneRenderHz": 50,
                "p95CpuSubmissionMs": 1.0, "p95InteractionStepMs": 20.0,
                "pixelWidth": 2560, "pixelHeight": 1440, "dpr": 2,
            }],
        }
        new = document("new")
        analysis = report.analyze(old, new)
        self.assertFalse(analysis["comparable"])
        text = report.render_report(old, new, analysis)
        self.assertIn("| 100 |", text)
        self.assertIn("旧记录器", text)

    def test_cli_writes_report(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            old_path = root / "old.json"
            new_path = root / "new.json"
            out_path = root / "report.md"
            old_path.write_text(json.dumps(document("old")), encoding="utf-8")
            new_path.write_text(json.dumps(document("new")), encoding="utf-8")
            self.assertEqual(report.main(["--old", str(old_path), "--new", str(new_path),
                                          "--output", str(out_path)]), 0)
            self.assertIn("护栏对比", out_path.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
