"""Compare QRhi DVD benchmark JSON files (legacy recorder or P0 schema v2).

Schema v2 guardrails are emitted only when both files have complete matching
acquisition metadata, identical dataset/viewport/lighting configuration and
non-empty, non-duplicate, intersecting measurements. Every other pair is shown
side by side with explicit reasons and no pass/fail performance guardrail.
"""
import argparse
import json
import math
from pathlib import Path


V2_REQUIRED_TOP = (
    "schemaVersion", "kind", "build", "qtVersion", "os", "kernel", "architecture",
    "backend", "deviceName", "deviceId", "vendorId", "deviceType", "driverVersion",
    "pixelWidth", "pixelHeight", "dpr", "samples", "requestedPhysicalWidth",
    "requestedPhysicalHeight", "logicalWidth", "logicalHeight", "theme", "motionLevel",
    "shellPreset", "lighting", "scene", "covers", "benchmarkConfig", "measurements",
    "gpuTimeMs", "gpuMemoryBytes",
)
V2_REQUIRED_ROW = (
    "totalDvdCount", "pixelWidth", "pixelHeight", "dpr", "samples",
    "frameSubmissions", "frameSubmissionHz", "interactionStepSamples",
    "frameIntervalSamples", "cpuSubmissionSamples", "p50InteractionStepMs",
    "p95InteractionStepMs", "p50FrameIntervalMs", "p95FrameIntervalMs",
    "p50CpuSubmissionMs", "p95CpuSubmissionMs", "rounds", "valid", "invalidReasons",
    "drawCalls", "textureEstimateBytes", "sourceTextureBytes", "gpuTimeMs", "gpuMemoryBytes",
)
V2_REQUIRED_ROUND = (
    "round", "durationSeconds", "frameSubmissions", "frameSubmissionHz",
    "interactionStepSamples", "frameIntervalSamples", "cpuSubmissionSamples",
    "p50InteractionStepMs", "p95InteractionStepMs", "p50FrameIntervalMs",
    "p95FrameIntervalMs", "p50CpuSubmissionMs", "p95CpuSubmissionMs", "valid",
)
CONTRACT_KEYS = (
    "os", "kernel", "architecture", "qtVersion", "backend", "deviceName",
    "deviceType", "deviceId", "vendorId", "driverVersion", "pixelWidth",
    "pixelHeight", "dpr", "samples", "requestedPhysicalWidth",
    "requestedPhysicalHeight", "logicalWidth", "logicalHeight", "theme",
    "motionLevel", "shellPreset", "lighting", "scene", "covers", "benchmarkConfig",
)
DEFAULT_ALLOWED_DIFFERENCES = ("build",)


def scalar(value):
    if value is None:
        return "—（缺失）"
    if isinstance(value, bool):
        return "true" if value else "false"
    return str(value)


def number(value, digits=2, suffix=""):
    if value is None:
        return "—（缺失）"
    if isinstance(value, bool):
        value = float(value)
    if isinstance(value, (int, float)) and not math.isfinite(value):
        return "—（非有限）"
    return f"{value:.{digits}f}{suffix}"


def row_metric(row, *keys, default=None):
    for key in keys:
        if key in row and row[key] is not None:
            return row[key]
    return default


def lighting_summary(data):
    lighting = data.get("lighting")
    if not isinstance(lighting, dict):
        return "—（缺失）"
    ordered = [
        ("hdrBackground", "HDR bg"), ("ibl", "IBL"), ("ao", "AO"),
        ("shadows", "shadows"), ("toneMapping", "tone map"),
    ]
    values = []
    for key, label in ordered:
        if key in lighting:
            values.append(f"{label}={str(bool(lighting[key])).lower()}")
        else:
            values.append(f"{label}=—")
    for key in ("exposure", "environmentIntensity", "environmentRotation",
                "environment", "environmentPreset", "debugView",
                "aoDepthAwareUpsampling", "legacyShadowBias"):
        if key in lighting:
            values.append(f"{key}={lighting[key]}")
        else:
            values.append(f"{key}=—")
    return ", ".join(values) if values else "—（缺失）"


def flatten(value, prefix=""):
    if isinstance(value, dict):
        result = {}
        for key in sorted(value):
            child = f"{prefix}.{key}" if prefix else str(key)
            result.update(flatten(value[key], child))
        return result
    if isinstance(value, list):
        # Lists (covers, rounds metadata) are compared as a single canonical value
        # so ordering/content changes are visible in the mismatch report.
        return {prefix: value}
    return {prefix: value}


def is_allowed(path, allowed):
    for prefix in allowed:
        if prefix == "*" or path == prefix or path.startswith(prefix + "."):
            return True
    return False


def contract_differences(old, new, allowed):
    old_flat = flatten({key: old.get(key) for key in CONTRACT_KEYS})
    new_flat = flatten({key: new.get(key) for key in CONTRACT_KEYS})
    paths = sorted(set(old_flat) | set(new_flat))
    differences = []
    for path in paths:
        if is_allowed(path, allowed):
            continue
        old_value = old_flat.get(path, "<missing>")
        new_value = new_flat.get(path, "<missing>")
        if old_value != new_value:
            differences.append((path, old_value, new_value))
    return differences


def measurement_rows(document):
    """Returns (rows_by_count, duplicate_counts, malformed_reasons)."""
    rows = {}
    duplicates = []
    malformed = []
    raw = document.get("measurements")
    if not isinstance(raw, list):
        return rows, duplicates, ["measurements_missing_or_not_list"]
    if not raw:
        malformed.append("empty_measurements")
    for index, row in enumerate(raw):
        if not isinstance(row, dict):
            malformed.append(f"measurement[{index}]_not_object")
            continue
        count = row.get("totalDvdCount")
        if not isinstance(count, int) or isinstance(count, bool) or count <= 0:
            malformed.append(f"measurement[{index}]_invalid_totalDvdCount")
            continue
        if count in rows:
            duplicates.append(count)
            continue
        rows[count] = row
    return rows, duplicates, malformed


def missing_paths(document, required, prefix=""):
    missing = []
    for key in required:
        path = f"{prefix}.{key}" if prefix else key
        if key not in document:
            missing.append(path)
    return missing


def numeric_positive(value):
    return isinstance(value, (int, float)) and not isinstance(value, bool) \
        and math.isfinite(value) and value > 0


def numeric_nonnegative(value):
    return isinstance(value, (int, float)) and not isinstance(value, bool) \
        and math.isfinite(value) and value >= 0


def validate_v2_document(document, label):
    issues = {}
    missing = missing_paths(document, V2_REQUIRED_TOP)
    build = document.get("build")
    if isinstance(build, dict):
        missing += [f"build.{key}" for key in ("commit", "dirty", "patchSummary", "source")
                    if key not in build]
        if not isinstance(build.get("commit"), str) or not build.get("commit"):
            missing.append("build.commit_nonempty")
        if not isinstance(build.get("dirty"), bool):
            missing.append("build.dirty_bool")
    elif "build" in document:
        missing.append("build_object")
    rows, duplicates, malformed = measurement_rows(document)
    if missing:
        issues[f"{label}.missing_fields"] = missing
    if duplicates:
        issues[f"{label}.duplicate_counts"] = sorted(set(duplicates))
    if malformed:
        issues[f"{label}.measurements"] = malformed
        return rows, issues
    if not rows:
        issues[f"{label}.measurements"] = ["empty_measurements"]
    config = document.get("benchmarkConfig")
    if not isinstance(config, dict) or not all(
            isinstance(config.get(key), int) and not isinstance(config.get(key), bool)
            for key in ("warmupMs", "roundMs", "rounds")) or config.get("rounds", 0) < 1:
        issues.setdefault(f"{label}.benchmarkConfig", []).append("invalid_benchmark_config")
    if not isinstance(document.get("lighting"), dict):
        issues.setdefault(f"{label}.lighting", []).append("lighting_not_object")
    if not isinstance(document.get("scene"), dict):
        issues.setdefault(f"{label}.scene", []).append("scene_not_object")
    if not isinstance(document.get("covers"), list) or not document.get("covers"):
        issues.setdefault(f"{label}.covers", []).append("covers_missing_or_empty")
    for key in ("gpuTimeMs", "gpuMemoryBytes", "driverVersion"):
        if document.get(key) is not None:
            # Driver memory/time must stay null unless a documented source exists;
            # an explicit value is accepted only with a matching source object.
            status = document.get("gpuFeatureStatus")
            if not isinstance(status, dict) or not status.get(
                    "timestampQuerySource" if key == "gpuTimeMs" else
                    "driverMemorySource" if key == "gpuMemoryBytes" else "driverSource"):
                issues.setdefault(f"{label}.{key}", []).append("value_without_source")
    row_issues = {}
    rounds_expected = config.get("rounds") if isinstance(config, dict) else None
    for count, row in rows.items():
        problems = []
        problems += [f"missing_{key}" for key in missing_paths(row, V2_REQUIRED_ROW)]
        if not isinstance(row.get("pixelWidth"), int) or row.get("pixelWidth", 0) <= 0:
            problems.append("invalid_pixelWidth")
        if not isinstance(row.get("pixelHeight"), int) or row.get("pixelHeight", 0) <= 0:
            problems.append("invalid_pixelHeight")
        if row.get("valid") is not True or row.get("invalidReasons"):
            problems.append("recording_marked_invalid")
        frames = row.get("frameSubmissions")
        if not numeric_positive(frames) or frames < 2:
            problems.append("zero_or_too_few_frame_submissions")
        if not numeric_positive(row.get("frameSubmissionHz")):
            problems.append("non_positive_frameSubmissionHz")
        for key in ("cpuSubmissionSamples", "frameIntervalSamples", "interactionStepSamples"):
            value = row.get(key)
            if not isinstance(value, int) or isinstance(value, bool) or value <= 0:
                problems.append(f"empty_samples:{key}")
        for key in ("p95CpuSubmissionMs", "p95FrameIntervalMs", "p95InteractionStepMs"):
            if row.get(key) is None:
                problems.append(f"missing_sample_value:{key}")
            elif not numeric_positive(row.get(key)):
                problems.append(f"non_positive:{key}")
        for key in ("p50CpuSubmissionMs", "p50FrameIntervalMs", "p50InteractionStepMs"):
            if row.get(key) is None:
                problems.append(f"missing_sample_value:{key}")
            elif not numeric_nonnegative(row.get(key)):
                problems.append(f"invalid_value:{key}")
        for key in ("gpuTimeMs", "gpuMemoryBytes"):
            if row.get(key) is not None:
                problems.append(f"unexpected_{key}_without_source")
        rounds = row.get("rounds")
        if not isinstance(rounds, list) or not rounds:
            problems.append("missing_rounds")
        else:
            if rounds_expected is not None and len(rounds) != rounds_expected:
                problems.append("round_count_mismatch")
            round_frames = 0.0
            round_duration = 0.0
            for index, round_row in enumerate(rounds):
                if not isinstance(round_row, dict):
                    problems.append(f"round[{index}]_not_object")
                    continue
                problems += [f"round[{index}].missing_{key}" for key in
                             missing_paths(round_row, V2_REQUIRED_ROUND)]
                if round_row.get("valid") is not True:
                    problems.append(f"round[{index}]_marked_invalid")
                if not numeric_positive(round_row.get("durationSeconds")):
                    problems.append(f"round[{index}]_non_positive_duration")
                else:
                    round_duration += round_row["durationSeconds"]
                if not numeric_positive(round_row.get("frameSubmissions")) \
                        or round_row.get("frameSubmissions", 0) < 2:
                    problems.append(f"round[{index}]_zero_or_too_few_frame_submissions")
                else:
                    round_frames += round_row["frameSubmissions"]
                if not numeric_positive(round_row.get("frameSubmissionHz")):
                    problems.append(f"round[{index}]_non_positive_frameSubmissionHz")
                for key in ("cpuSubmissionSamples", "frameIntervalSamples", "interactionStepSamples"):
                    value = round_row.get(key)
                    if not isinstance(value, int) or isinstance(value, bool) or value <= 0:
                        problems.append(f"round[{index}]_empty_samples:{key}")
                for key in ("p95CpuSubmissionMs", "p95FrameIntervalMs", "p95InteractionStepMs"):
                    if not numeric_positive(round_row.get(key)):
                        problems.append(f"round[{index}]_missing_or_non_positive:{key}")
            if round_frames > 0 and numeric_positive(frames) and abs(round_frames - frames) > 0.5:
                problems.append("round_frame_sum_mismatch")
            if round_duration > 0 and numeric_positive(row.get("frameSubmissionHz")):
                expected_rate = frames / round_duration
                if expected_rate > 0 and abs(row["frameSubmissionHz"] - expected_rate) \
                        / expected_rate > 0.05:
                    problems.append("inconsistent_frameSubmissionHz")
        if problems:
            row_issues[str(count)] = sorted(set(problems))
    if row_issues:
        issues[f"{label}.rows"] = row_issues
    return rows, issues


def build_summary(document):
    build = document.get("build")
    if isinstance(build, dict) and build.get("commit"):
        dirty = "dirty" if build.get("dirty") else "clean"
        summary = build.get("patchSummary", "")
        return f"`{build['commit']}` ({dirty}; {summary})"
    legacy = document.get("baselineSha") or document.get("gitCommit")
    if legacy:
        return f"`{legacy}`（旧记录器，未记录 dirty/补丁摘要）"
    return "—（未记录 build 身份）"


def analyze(old, new, allowed_differences=DEFAULT_ALLOWED_DIFFERENCES):
    allowed = tuple(DEFAULT_ALLOWED_DIFFERENCES) + tuple(allowed_differences or ())
    old_schema = old.get("schemaVersion", 1)
    new_schema = new.get("schemaVersion", 1)
    old_rows, old_duplicates, old_malformed = measurement_rows(old)
    new_rows, new_duplicates, new_malformed = measurement_rows(new)
    issues = []
    if old_schema != 2 or new_schema != 2:
        issues.append("旧记录器 schema 或混合 schema 仅并列展示，无法按 schema v2 校验护栏。")
    if new_duplicates:
        issues.append(f"新版含重复计数条目：{sorted(set(new_duplicates))}")
    if old_duplicates:
        issues.append(f"旧版含重复计数条目：{sorted(set(old_duplicates))}")
    if new_malformed:
        issues.append("新版 measurements 异常：" + ", ".join(new_malformed))
    if old_malformed:
        issues.append("旧版 measurements 异常：" + ", ".join(old_malformed))
    if not old_rows:
        issues.append("旧版没有可用 measurements。")
    if not new_rows:
        issues.append("新版没有可用 measurements。")
    if new_rows and old_rows:
        if not (set(old_rows) & set(new_rows)):
            issues.append("两边作品数计数完全不相交，不能计算护栏。")
        elif set(old_rows) != set(new_rows):
            issues.append("两边作品数计数集合不一致，不能计算护栏。")
    validation_issues = {}
    if old_schema == 2:
        _, old_issues = validate_v2_document(old, "old")
        validation_issues.update(old_issues)
    if new_schema == 2:
        _, new_issues = validate_v2_document(new, "new")
        validation_issues.update(new_issues)
    for path, detail in validation_issues.items():
        if isinstance(detail, dict):
            for row_count, row_detail in detail.items():
                issues.append(f"元数据/测量校验失败 {path}[{row_count}]: {row_detail}")
        else:
            issues.append(f"元数据/测量校验失败 {path}: {detail}")
    differences = []
    if old_schema == 2 and new_schema == 2:
        differences = contract_differences(old, new, allowed)
        for path, old_value, new_value in differences:
            issues.append(f"同口径字段不一致 {path}: old={old_value!r}, new={new_value!r}")
    comparable = (old_schema == 2 and new_schema == 2 and not issues
                  and bool(old_rows) and bool(new_rows))
    return {
        "old_schema": old_schema,
        "new_schema": new_schema,
        "old_rows": old_rows,
        "new_rows": new_rows,
        "issues": issues,
        "comparability_count_differences": differences,
        "validation_issues": validation_issues,
        "comparable": comparable,
        "allowed_differences": list(allowed),
    }


def percent_change(old_value, new_value):
    if old_value is None or new_value is None:
        return None
    if old_value == 0:
        return None
    return (new_value - old_value) / abs(old_value) * 100.0


def render_report(old, new, analysis):
    old_schema = analysis["old_schema"]
    new_schema = analysis["new_schema"]
    old_rows = analysis["old_rows"]
    new_rows = analysis["new_rows"]
    backend = new.get("backend", "—")
    device = new.get("deviceName") or "未记录"
    new_size = new.get("pixelWidth", new.get("pixelHeight"))
    if new_size is None and new_rows:
        first_new = next(iter(new_rows.values()))
        new_size = f"{first_new.get('pixelWidth', '—')}×{first_new.get('pixelHeight', '—')}"
    else:
        new_size = f"{new.get('pixelWidth', '—')}×{new.get('pixelHeight', '—')}"
    config = new.get("benchmarkConfig") if isinstance(new.get("benchmarkConfig"), dict) else {}
    lines = [
        "# QRhi DVD 独立 Demo 性能记录", "",
        f"- Qt：旧版 {scalar(old.get('qtVersion'))}，新版 {scalar(new.get('qtVersion'))}；"
        f"新版后端：{scalar(backend)}；GPU：{scalar(device)}；设备类型：{scalar(new.get('deviceType'))}；"
        f"deviceId={scalar(new.get('deviceId'))} vendorId={scalar(new.get('vendorId'))}。",
        f"- 构建：旧版 {build_summary(old)}（schema {old_schema}）；"
        f"新版 {build_summary(new)}（schema {new_schema}）。",
        f"- 驱动版本：{scalar(new.get('driverVersion'))}"
        + (f"；原因：{new.get('driverVersionUnavailableReason')}"
           if new.get("driverVersion") is None and new.get("driverVersionUnavailableReason") else ""),
        f"- 新版视口：{new_size} 物理像素，DPR {new.get('dpr', '—')}，MSAA ×{new.get('samples', '—')}；"
        f"warm-up {config.get('warmupMs', '—')} ms，{config.get('rounds', '—')} 轮 × "
        f"{config.get('roundMs', '—')} ms。",
        f"- 新版光照：{lighting_summary(new)}。",
        f"- 场景摘要：{json.dumps(new.get('scene'), ensure_ascii=False, sort_keys=True) if new.get('scene') else '—（缺失）'}。",
        f"- GPU 时间/驱动显存：新版 gpuTimeMs={scalar(new.get('gpuTimeMs'))}，"
        f"gpuMemoryBytes={scalar(new.get('gpuMemoryBytes'))}；"
        f"时间来源/原因：{new.get('gpuTimeUnavailableReason') or (new.get('gpuFeatureStatus') or {}).get('timestampQueryUnavailableReason', '—')}；"
        f"显存来源/原因：{new.get('gpuMemoryUnavailableReason') or (new.get('gpuFeatureStatus') or {}).get('driverMemoryUnavailableReason', '—')}。",
        "- 使用相同的合成源封面与作品列表，固定镜头下横移书架；"
        "仅记录 CPU 提交、事件步进和渲染器估算，不是显示呈现 FPS，也不是 GPU 时间。",
        "",
    ]
    if analysis["issues"]:
        lines += ["## 校验与同口径问题", ""]
        lines += [f"- {issue}" for issue in analysis["issues"]]
        lines += [""]
    lines += [
        "| DVD 数量 | 旧场景渲染 Hz | 新帧提交 Hz | 旧/新 P95 交互步 ms | 旧/新 P95 CPU 提交 ms | 新 P50/P95 帧间隔 ms | 旧/新进程 CPU s | 新 Draw Calls | 新源封面纹理 MiB | GPU 时间 ms |",
        "| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
    ]
    for count in sorted(set(old_rows) | set(new_rows)):
        row = new_rows.get(count, {})
        previous = old_rows.get(count, {})
        old_render = row_metric(previous, "sceneRenderHz", "frameSubmissionHz")
        old_step = row_metric(previous, "p95InteractionStepMs")
        new_step = row_metric(row, "p95InteractionStepMs")
        old_cpu = row_metric(previous, "p95CpuSubmissionMs")
        new_cpu = row_metric(row, "p95CpuSubmissionMs")
        p50_frame = row_metric(row, "p50FrameIntervalMs")
        p95_frame = row_metric(row, "p95FrameIntervalMs")
        old_process = row_metric(previous, "processCpuSeconds")
        new_process = row_metric(row, "processCpuSeconds")
        source_bytes = row_metric(row, "sourceTextureBytes")
        source_mib = None if source_bytes is None else source_bytes / 1048576
        lines.append(
            f"| {count} | {number(old_render)} | {number(row.get('frameSubmissionHz'))} | "
            f"{number(old_step)} / {number(new_step)} | {number(old_cpu)} / {number(new_cpu)} | "
            f"{number(p50_frame)} / {number(p95_frame)} | "
            f"{number(old_process)} / {number(new_process)} | "
            f"{row.get('drawCalls', '—')} | {number(source_mib)} | "
            f"{number(row.get('gpuTimeMs'))} |"
        )
    if analysis["comparable"]:
        lines += ["", "## 护栏对比（同口径 schema v2，>5% 退化标记 ⚠）", "",
                  "仅构建身份字段被视为实验变量；其余元数据、场景/封面摘要、灯光和采集参数必须完全一致。",
                  "",
                  "| DVD 数量 | ΔP95 CPU 提交 | ΔP95 帧间隔 | ΔP95 交互步 | 帧提交 Hz 变化 |",
                  "| ---: | ---: | ---: | ---: | ---: |"]
        for count in sorted(new_rows):
            row = new_rows[count]
            previous = old_rows[count]
            def change(key):
                value = percent_change(previous.get(key), row.get(key))
                if value is None:
                    return "—（缺失）"
                return f"{value:+.1f}%{' ⚠' if value > 5.0 else ''}"
            hz_change = percent_change(previous.get("frameSubmissionHz"), row.get("frameSubmissionHz"))
            hz_text = "—（缺失）" if hz_change is None else \
                f"{hz_change:+.1f}%{' ⚠' if hz_change < -5.0 else ''}"
            lines.append(
                f"| {count} | {change('p95CpuSubmissionMs')} | "
                f"{change('p95FrameIntervalMs')} | {change('p95InteractionStepMs')} | {hz_text} |"
            )
    else:
        lines += ["", "## 护栏未计算", "",
                  "旧版/新版不满足同口径 schema v2 校验，禁止给出性能达标/退化护栏；"
                  "上表仅并列展示，保留原始 JSON。"]
    lines += [
        "", "## 计数说明",
        "- Draw Calls 包含显示颜色编码 pass；旧 Qt Quick 3D 的内部 Draw Calls 未采集。",
        "- `sourceTextureBytes` 为 GPU 源纹理 texel/mipmap 估算；`textureEstimateBytes` 另含渲染器自建目标（包括 AO 目标实际格式），"
        "均不含驱动对齐、隐式缓存及真实 GPU 分配。旧统计曾漏计整张 AO 目标，不能把前后估算差直接当作实际新增显存。",
        "- 缺测字段在 JSON 中保持 `null` 并附原因，本报告显示为缺失，不折算为 0 ms。",
        "- 进程 CPU 时间包括进程内所有线程；短采样受系统计时粒度影响。",
        "- `--old` 与 `--new` 指定原始 JSON；manifest/截图的说明与哈希见对应 visual-probe 输出。", "",
    ]
    return "\n".join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--old", "--baseline", dest="old", type=Path, required=True)
    parser.add_argument("--new", "--candidate", dest="new", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument(
        "--allow-diff", default="",
        help="逗号分隔的额外预声明实验变量路径（默认仅允许 build.* 不同）。")
    args = parser.parse_args(argv)
    old = json.loads(args.old.read_text(encoding="utf-8-sig"))
    new = json.loads(args.new.read_text(encoding="utf-8-sig"))
    extra_allowed = [part.strip() for part in args.allow_diff.split(",") if part.strip()]
    analysis = analyze(old, new, extra_allowed)
    report = render_report(old, new, analysis)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(report, encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
