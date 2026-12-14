#!/usr/bin/env python3
"""Summarise an Xcode Metal System Trace without relying on screenshots.

The trace tables use a compact XML format: repeated cells point at an earlier
cell with ``ref=``.  This tool resolves those references and reports facts
that are useful for A/B acceptance:

* render/compute/blit encoder counts and frame coverage;
* command-buffer submission count, encoder count and GPU encoder time;
* named texture allocations, dimensions and pixel formats;
* LOD/HLOD/terrain-like resource names and their largest dimensions;
* optional GPU execution-channel durations and ray-tracing counter samples.

It intentionally reports observations only.  A parameter value or a Metal
encoder count is not treated as proof of a visible effect by itself.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict
from pathlib import Path
from typing import Optional


XPATH = "/trace-toc/run[@number=\"1\"]/data/table[@schema=\"{schema}\"]"
DIM_RE = re.compile(
    r"(?P<w>[0-9][0-9,]*)\s*x\s*(?P<h>[0-9][0-9,]*)(?:\s*,\s*(?P<fmt>[A-Za-z0-9_.-]+))?"
)
SIZE_RE = re.compile(r"(?P<n>[0-9][0-9,.]*)\s*(?P<u>Bytes|KiB|MiB|GiB)")
ENCODER_RE = re.compile(r"^(?:\[\d+\]\s*)?(Render|Compute|Blit) Command\b")
LOD_RE = re.compile(r"(?i)(?:\b|[_+.-])(lod|hlod|terrain|chunk|stream|impostor|billboard)(?:\b|[_+.-])")


def export_table(trace: Path, schema: str, output: Path) -> Path:
    """Export one small/targeted table with xctrace."""
    output.parent.mkdir(parents=True, exist_ok=True)
    xpath = XPATH.format(schema=schema)
    cmd = ["xcrun", "xctrace", "export", str(trace), "--xpath", xpath, "--output", str(output)]
    subprocess.run(cmd, check=True)
    return output


def parse_xml(path: Path) -> tuple[ET.Element, dict[str, ET.Element]]:
    tree = ET.parse(path)
    root = tree.getroot()
    ids = {e.attrib["id"]: e for e in root.iter() if "id" in e.attrib}
    return root, ids


def cell_fmt(cell: ET.Element, ids: dict[str, ET.Element]) -> str:
    current = cell
    seen: set[str] = set()
    while "fmt" not in current.attrib and "ref" in current.attrib:
        ref = current.attrib["ref"]
        if ref in seen or ref not in ids:
            return ""
        seen.add(ref)
        current = ids[ref]
    return current.attrib.get("fmt", "")


def rows(path: Path) -> tuple[list[ET.Element], dict[str, ET.Element]]:
    root, ids = parse_xml(path)
    return root.findall(".//row"), ids


def parse_bytes(fmt: str) -> Optional[int]:
    match = SIZE_RE.search(fmt or "")
    if not match:
        return None
    value = float(match.group("n").replace(",", ""))
    multiplier = {"Bytes": 1, "KiB": 1024, "MiB": 1024**2, "GiB": 1024**3}[match.group("u")]
    return int(value * multiplier)


def parse_dim(fmt: str) -> tuple[Optional[int], Optional[int], Optional[str]]:
    match = DIM_RE.search(fmt or "")
    if not match:
        return None, None, None
    return (
        int(match.group("w").replace(",", "")),
        int(match.group("h").replace(",", "")),
        match.group("fmt"),
    )


def encoder_summary(path: Path) -> dict:
    table_rows, ids = rows(path)
    counts: Counter[str] = Counter()
    frame_counts: Counter[str] = Counter()
    samples: list[dict] = []
    for row in table_rows:
        labels = [cell_fmt(e, ids) for e in row if e.tag == "metal-object-label"]
        encoder = next((x for x in labels if ENCODER_RE.match(x)), "")
        if not encoder:
            continue
        kind = ENCODER_RE.match(encoder).group(1)  # type: ignore[union-attr]
        counts[kind] += 1
        frame = next((cell_fmt(e, ids) for e in row if e.tag == "gpu-frame-number"), "")
        if frame:
            frame_counts[frame] += 1
        if len(samples) < 12:
            samples.append({"kind": kind, "label": encoder, "frame": frame})
    return {
        "rows": len(table_rows),
        "encoders": dict(counts),
        "totalEncoders": sum(counts.values()),
        "frames": len(frame_counts),
        "frameEncoderCounts": dict(frame_counts),
        "samples": samples,
    }


def command_buffer_summary(path: Path) -> dict:
    table_rows, ids = rows(path)
    submissions = 0
    encoder_total = 0
    encoder_time_ns = 0
    durations_ns: list[int] = []
    for row in table_rows:
        event = next((cell_fmt(e, ids) for e in row if e.tag == "metal-event-name"), "")
        if event != "CommandBufferSubmission":
            continue
        submissions += 1
        narrative = " ".join(cell_fmt(e, ids) for e in row if e.tag == "narrative")
        match = re.search(r"with\s+(\d+)\s+encoders", narrative)
        if match:
            encoder_total += int(match.group(1))
        durations = [cell_fmt(e, ids) for e in row if e.tag == "duration"]
        if durations:
            value = parse_duration_ns(durations[0])
            if value is not None:
                durations_ns.append(value)
        if len(durations) > 1:
            value = parse_duration_ns(durations[1])
            if value is not None:
                encoder_time_ns += value
    return {
        "rows": len(table_rows),
        "submissions": submissions,
        "encoderTotal": encoder_total,
        "encoderTimeNs": encoder_time_ns,
        "submissionDurationsNs": durations_ns,
        "submissionDurationMedianNs": median(durations_ns),
    }


def parse_duration_ns(fmt: str) -> Optional[int]:
    match = re.search(r"([0-9][0-9,.]*)\s*(ns|µs|us|ms|s)", fmt or "")
    if not match:
        return None
    value = float(match.group(1).replace(",", ""))
    multiplier = {"ns": 1, "µs": 1_000, "us": 1_000, "ms": 1_000_000, "s": 1_000_000_000}[match.group(2)]
    return int(value * multiplier)


def median(values: list[int]) -> Optional[int]:
    if not values:
        return None
    values = sorted(values)
    return values[len(values) // 2]


def resource_summary(path: Path) -> dict:
    table_rows, ids = rows(path)
    unique: dict[tuple[str, str, int, int, str], dict] = {}
    named: Counter[str] = Counter()
    formats: Counter[str] = Counter()
    dimensions: Counter[str] = Counter()
    total_bytes = 0
    texture_rows = 0
    lod_resources: list[dict] = []
    for row in table_rows:
        event = next((cell_fmt(e, ids) for e in row if e.tag == "gpu-memory-event-name"), "")
        resource_type = next((cell_fmt(e, ids) for e in row if e.tag == "metal-object-label" and cell_fmt(e, ids) in {"Texture", "Buffer", "Sampler", "Heap"}), "")
        description = next((cell_fmt(e, ids) for e in row if e.tag == "formatted-label"), "")
        if not description:
            continue
        label = description.split(" (", 1)[0]
        width, height, pixel_format = parse_dim(description)
        size = next((parse_bytes(cell_fmt(e, ids)) for e in row if e.tag == "size-in-bytes"), None)
        if event == "Texture" or resource_type == "Texture" or width is not None:
            texture_rows += 1
            if pixel_format:
                formats[pixel_format] += 1
            if width and height:
                dimensions[f"{width}x{height}"] += 1
        if size:
            total_bytes += size
        key = (label, resource_type, width or 0, height or 0, pixel_format or "")
        unique[key] = {
            "label": label,
            "description": description,
            "resourceType": resource_type,
            "width": width,
            "height": height,
            "format": pixel_format,
            "bytes": size,
        }
        if LOD_RE.search(label) or LOD_RE.search(description):
            named[label] += 1
            if len(lod_resources) < 80:
                lod_resources.append(unique[key])
    all_named = sorted(unique.values(), key=lambda x: (x["label"], x["width"] or 0, x["height"] or 0))
    largest = sorted(
        (x for x in all_named if x["width"] and x["height"]),
        key=lambda x: (x["width"] * x["height"], x["bytes"] or 0),
        reverse=True,
    )[:20]
    lod_resources = sorted(lod_resources, key=lambda x: ((x["width"] or 0) * (x["height"] or 0), x["label"]), reverse=True)
    return {
        "rows": len(table_rows),
        "uniqueResources": len(unique),
        "textureRows": texture_rows,
        "namedTextureBytesFromRows": total_bytes,
        "formats": dict(formats),
        "dimensions": dict(dimensions),
        "largestNamedResources": largest,
        "lodLikeResourceCount": len(named),
        "lodLikeLabels": dict(named.most_common(80)),
        "lodLikeSamples": lod_resources,
    }


def stream_records(path: Path):
    """Resolve xctrace cells while keeping large counter tables bounded."""
    columns = []
    refs = {}
    stack = []
    for event, elem in ET.iterparse(path, events=("start", "end")):
        if event == "start":
            stack.append(elem)
            continue
        if elem.tag == "schema":
            columns = [x.findtext("mnemonic") for x in elem.findall("col")]
        if elem.tag == "row":
            for cell in elem.iter():
                identity = cell.get("id")
                if identity and cell.tag != "start-time":
                    refs[identity] = {
                        "fmt": cell.get("fmt", ""),
                        "raw": (cell.text or "").strip(),
                        "tag": cell.tag,
                    }
            record = {}
            for name, cell in zip(columns, elem):
                if cell.get("ref"):
                    value = refs.get(cell.get("ref"), {})
                else:
                    value = {"fmt": cell.get("fmt", ""),
                             "raw": (cell.text or "").strip(), "tag": cell.tag}
                record[name] = value
            yield record
            if len(stack) > 1:
                stack[-2].remove(elem)
            elem.clear()
        stack.pop()


def gpu_interval_summary(path: Path) -> dict:
    channels = Counter()
    duration_by_channel = defaultdict(int)
    states = Counter()
    scopes = Counter()
    rows_seen = 0
    for row in stream_records(path):
        rows_seen += 1
        channel = row.get("channel-name", {}).get("fmt", "unknown")
        state = row.get("state", {}).get("fmt", "unknown")
        process = row.get("process", {}).get("fmt", "") or "unattributed"
        channels[channel] += 1
        states[state] += 1
        scopes[process] += 1
        duration = row.get("duration", {}).get("raw", "")
        if duration.isdigit():
            duration_by_channel[channel] += int(duration)
    return {
        "rows": rows_seen, "channels": dict(channels), "states": dict(states),
        "processScopes": dict(scopes), "durationNsByChannel": dict(duration_by_channel),
        "scopeNote": "GPU intervals may include other processes; unattributed rows are not assigned to the game. Channel durations can overlap.",
    }


def counter_summary(path: Path) -> dict:
    stats = {}
    for row in stream_records(path):
        name = row.get("name", {}).get("fmt", "unknown")
        raw = row.get("value", {}).get("raw", "")
        duration = row.get("duration", {}).get("raw", "")
        try:
            value, ns = float(raw), int(duration)
        except ValueError:
            continue
        item = stats.setdefault(name, {"samples": 0, "nonzeroSamples": 0,
            "min": value, "max": value, "sampleDurationNs": 0, "weightedSum": 0.0})
        item["samples"] += 1
        item["nonzeroSamples"] += int(value != 0)
        item["min"] = min(item["min"], value)
        item["max"] = max(item["max"], value)
        item["sampleDurationNs"] += ns
        item["weightedSum"] += value * ns
    for item in stats.values():
        item["durationWeightedMean"] = item.pop("weightedSum") / (item["sampleDurationNs"] or 1)
    return {"counters": stats, "scopeNote": "Hardware counters are device-wide, not automatically attributable to Endfield alone."}


def table_path(trace: Path, schema: str, directory: Path, export: bool) -> Path:
    out = directory / f"{schema}.xml"
    if export or not out.exists():
        export_table(trace, schema, out)
    return out


def analyse(trace: Path, output_dir: Path, include_gpu: bool, export: bool) -> dict:
    output_dir.mkdir(parents=True, exist_ok=True)
    encoders = table_path(trace, "metal-application-encoders-list", output_dir, export)
    resources = table_path(trace, "metal-resource-allocations", output_dir, export)
    submissions = table_path(trace, "metal-application-command-buffer-submissions", output_dir, export)
    result = {
        "trace": str(trace),
        "encoders": encoder_summary(encoders),
        "resources": resource_summary(resources),
        "commandBuffers": command_buffer_summary(submissions),
    }
    if include_gpu:
        gpu = table_path(trace, "metal-gpu-intervals", output_dir, export)
        result["gpuIntervals"] = gpu_interval_summary(gpu)
    return result


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path, help=".trace bundle produced by xctrace")
    parser.add_argument("--output-dir", type=Path, default=None, help="directory for exported XML and JSON")
    parser.add_argument("--include-gpu-intervals", action="store_true", help="also parse the large GPU interval table")
    parser.add_argument("--export", action="store_true", help="re-export tables even if XML files exist")
    args = parser.parse_args(argv)
    if args.output_dir is None:
        args.output_dir = args.trace.with_name(args.trace.name + ".summary")
    result = analyse(args.trace, args.output_dir, args.include_gpu_intervals, args.export)
    output = args.output_dir / "summary.json"
    output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n")
    print(json.dumps({"encoders": {k:v for k,v in result["encoders"].items() if k != "frameEncoderCounts"}, "resources": {k:v for k,v in result["resources"].items() if k not in {"lodLikeLabels", "lodLikeSamples", "largestNamedResources"}}, "commandBuffers": {k:v for k,v in result["commandBuffers"].items() if k != "submissionDurationsNs"}}, ensure_ascii=False, indent=2))
    print(f"summary={output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
