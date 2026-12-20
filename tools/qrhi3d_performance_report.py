"""Compare QRhi DVD benchmark JSON files (legacy recorder or P0 schema v2)."""
import argparse
import json
from pathlib import Path


def number(value, digits=2, suffix=""):
    return "—" if value is None else f"{value:.{digits}f}{suffix}"


def row_metric(row, *keys, default=None):
    for key in keys:
        if key in row and row[key] is not None:
            return row[key]
    return default


def lighting_summary(data):
    lighting = data.get("lighting") or {}
    if not isinstance(lighting, dict):
        return "—"
    ordered = [
        ("hdrBackground", "HDR bg"),
        ("ibl", "IBL"),
        ("ao", "AO"),
        ("shadows", "shadows"),
        ("toneMapping", "tone map"),
    ]
    values = []
    for key, label in ordered:
        if key in lighting:
            values.append(f"{label}={str(bool(lighting[key])).lower()}")
    for key in ("exposure", "environmentIntensity", "environmentRotation"):
        if key in lighting:
            values.append(f"{key}={lighting[key]}")
    for key in ("environment", "environmentPreset", "debugView", "aoDepthAwareUpsampling"):
        if key in lighting:
            values.append(f"{key}={lighting[key]}")
    return ", ".join(values) if values else "—"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--old", "--baseline", dest="old", type=Path, required=True)
    parser.add_argument("--new", "--candidate", dest="new", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    old = json.loads(args.old.read_text(encoding="utf-8-sig"))
    new = json.loads(args.new.read_text(encoding="utf-8-sig"))
    old_rows = {row["totalDvdCount"]: row for row in old["measurements"]}
    new_rows = {row["totalDvdCount"]: row for row in new["measurements"]}
    old_schema = old.get("schemaVersion", 1)
    new_schema = new.get("schemaVersion", 1)
    backend = new.get("backend", "—")
    device = new.get("deviceName") or "未记录"
    config = new.get("benchmarkConfig") or {}
    resolution = (
        f"{new.get('pixelWidth', new.get('measurements', [{}])[0].get('pixelWidth', '—'))}×"
        f"{new.get('pixelHeight', new.get('measurements', [{}])[0].get('pixelHeight', '—'))}"
        f" 物理像素"
    )
    dpr = new.get("dpr", "—")
    samples = new.get("samples", "—")
    lines = [
        "# QRhi DVD 独立 Demo 性能记录", "",
        f"- Qt：旧版 {old.get('qtVersion', '—')}，新版 {new.get('qtVersion', '—')}；后端：{backend}；GPU：{device}。",
        f"- 提交：旧版 `{old.get('baselineSha', old.get('gitCommit', '—'))}`（schema {old_schema}），"
        f"新版 `{new.get('baselineSha', new.get('gitCommit', '—'))}`（schema {new_schema}）。",
        f"- 新版视口：{resolution}，DPR {dpr}，MSAA ×{samples}；"
        f"warm-up {config.get('warmupMs', '—')} ms，{config.get('rounds', '—')} 轮 × {config.get('roundMs', '—')} ms。",
        f"- 新版光照：{lighting_summary(new)}。",
        "- 使用相同的合成源封面与作品列表（8 张确定性封面），固定镜头下横移书架；"
        "仅记录 CPU 提交、事件步进和渲染器估算，不是显示呈现 FPS。",
        "- GPU 时间与真实驱动显存未采集：JSON 保持 `null` 并记录原因；需 PIX / Xcode GPU Capture 实测。",
        "",
        "| DVD 数量 | 旧场景渲染 Hz | 新帧提交 Hz | 旧/新 P95 交互步 ms | 旧/新 P95 CPU 提交 ms | 新 P50/P95 帧间隔 ms | 旧/新进程 CPU s | 新 Draw Calls | 新源封面纹理 MiB | GPU 时间 ms |",
        "| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
    ]
    mismatch = False
    for count in sorted(new_rows):
        row = new_rows[count]
        previous = old_rows.get(count, {})
        dimensions = ("pixelWidth", "pixelHeight", "dpr")
        if previous and any(
            key in previous and key in row and previous[key] != row[key]
            for key in dimensions
        ):
            mismatch = True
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

    # Optional same-schema guardrail summary. The known legacy baseline uses a
    # different recorder schema, so it is reported as not directly comparable.
    if mismatch:
        lines += ["", "⚠ 旧版与新版视口/DPR 不同：表中仅并列展示，不能作为同口径性能退化结论；"
                  "护栏对比需用相同物理像素与 DPR 重新采集 baseline。"]
    if old_schema == new_schema and not mismatch and any(
        "p95CpuSubmissionMs" in row for row in old["measurements"]
    ):
        lines += ["", "## 护栏对比（同 schema，≥5% 退化标记）", "",
                  "| DVD 数量 | ΔP95 CPU 提交 | ΔP95 帧间隔 | ΔP95 交互步 | 帧提交 Hz 变化 |",
                  "| ---: | ---: | ---: | ---: | ---: |"]
        for count in sorted(new_rows):
            row = new_rows[count]
            previous = old_rows.get(count)
            if not previous:
                continue
            def change(key):
                a, b = previous.get(key), row.get(key)
                if a in (None, 0) or b is None:
                    return "—"
                return (b - a) / abs(a) * 100.0
            def pct(value):
                if value == "—":
                    return value
                return f"{value:+.1f}%{' ⚠' if value > 5.0 else ''}"
            hz_a, hz_b = previous.get("frameSubmissionHz"), row.get("frameSubmissionHz")
            hz_change = "—" if not hz_a or hz_b is None else (hz_b - hz_a) / hz_a * 100.0
            hz_text = "—" if hz_change == "—" else f"{hz_change:+.1f}%{' ⚠' if hz_change < -5.0 else ''}"
            lines.append(
                f"| {count} | {pct(change('p95CpuSubmissionMs'))} | "
                f"{pct(change('p95FrameIntervalMs'))} | {pct(change('p95InteractionStepMs'))} | {hz_text} |"
            )
    else:
        lines += ["", "旧版基线使用旧记录器 schema，无法逐字段计算同口径回归；"
                  "仅并列展示且保留原始 JSON。护栏口径需用同一 P0 schema 重新采集基线后对比。"]

    lines += [
        "", "## 计数说明",
        "- Draw Calls 包含显示颜色编码 pass；旧 Qt Quick 3D 的内部 Draw Calls 未采集。",
        "- `sourceTextureBytes` 为 GPU 源纹理 texel/mipmap 估算；`textureEstimateBytes` 另含渲染器自建目标，"
        "均不含驱动对齐、隐式缓存及真实 GPU 分配。四倍 MSAA 主色/深度/resolve 与透射目标按代码估算。",
        "- 进程 CPU 时间包括进程内所有线程；短采样受系统计时粒度影响。",
        "- `--old` 与 `--new` 指定原始 JSON；manifest/截图的说明与哈希见对应 visual-probe 输出。", "",
    ]
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text("\n".join(lines), encoding="utf-8")


if __name__ == "__main__":
    main()
