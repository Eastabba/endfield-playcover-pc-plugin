#!/usr/bin/env python3
"""Request a process-scoped PC texture A/B through the plugin's main-thread tick."""
import argparse
import json
import os
from pathlib import Path
import tempfile
import time


PROJECT = Path(__file__).resolve().parents[1]
GAME_CHANNEL = Path.home() / "Library/Containers/com.gryphline.endfield.ios/Data/tmp"


def fixture_path(path):
    temporary = Path("/tmp").resolve()
    parts = path.relative_to(temporary).parts if path.is_relative_to(temporary) else ()
    return bool(parts and parts[0].startswith("ufr-"))


def request_channel(path):
    path = path.resolve()
    if path != GAME_CHANNEL.resolve() and not fixture_path(path):
        raise ValueError("Request channel must be the established game Data/tmp or /tmp/ufr-* fixture")
    return path


def evidence_path(path):
    if path.is_symlink():
        raise ValueError("Evidence destination must not be a symlink")
    path = path.resolve()
    evidence_roots = [PROJECT / "docs/evidence", PROJECT / "validation"]
    if path.suffix != ".json" or not (fixture_path(path) or any(path.is_relative_to(root) for root in evidence_roots)):
        raise ValueError("Evidence must be JSON inside project evidence/validation or /tmp/ufr-*")
    if path.exists():
        try:
            existing = load(path)
        except (ValueError, OSError):
            raise ValueError("Refusing to overwrite a non-status evidence file") from None
        if not isinstance(existing, dict) or existing.get("schema") != "ufr.pc-textures.status.v1":
            raise ValueError("Refusing to overwrite a non-status evidence file")
    return path


def load(path):
    data = path.read_bytes()
    if not 0 < len(data) <= 8 * 1024 * 1024:
        raise ValueError(f"Unexpected status size: {path}")
    return json.loads(data)


def atomic_json(path, document):
    fd, temporary = tempfile.mkstemp(prefix=path.name + ".stage.", dir=path.parent)
    try:
        with os.fdopen(fd, "w") as stream:
            json.dump(document, stream, indent=2)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def atomic_json_exclusive(path, document):
    """Publish a request without allowing a concurrent caller to replace it."""
    fd, temporary = tempfile.mkstemp(prefix=path.name + ".stage.", dir=path.parent)
    try:
        with os.fdopen(fd, "w") as stream:
            json.dump(document, stream, indent=2)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        try:
            os.link(temporary, path)
        except FileExistsError:
            raise SystemExit("A plugin request is already pending; wait for its acknowledgement") from None
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def summary(status):
    entries = []
    for entry in status.get("entries", []):
        gpu = entry.get("gpuByteReadback", {})
        draw = entry.get("gpuDrawEvidence", {})
        original_draw = entry.get("originalGPUDrawEvidence", entry.get("originalGPUDrawEvidenceAtRestore", {}))
        entries.append({"name": entry["name"], "phase": entry["phase"],
                        "bindings": entry.get("materialBindings"),
                        "suppressed": entry.get("bindingSuppressed"),
                        "propertyID": entry.get("boundPropertyID"),
                        "shader": entry.get("boundShader"),
                        "gpuByteMatch": gpu.get("matched"),
                        "completedDraws": draw.get("completedDraws"),
                        "originalCompletedDraws": original_draw.get("completedDraws"),
                        "completedDeclaredResourceDraws": draw.get("completedDeclaredResourceDraws"),
                        "originalCompletedDeclaredResourceDraws": original_draw.get("completedDeclaredResourceDraws"),
                        "completedDeclaredResourceIndirectDraws": draw.get("completedDeclaredResourceIndirectDraws"),
                        "originalCompletedDeclaredResourceIndirectDraws": original_draw.get("completedDeclaredResourceIndirectDraws"),
                        "originalMetal": entry.get("originalMetal"),
                        "replacementMetal": entry.get("metal")})
    return {"pid": status.get("pid"), "timeUnixSeconds": status.get("timeUnixSeconds"),
            "sourceSHA256": status.get("sourceSHA256"),
            "ready": status.get("ready"), "initializationError": status.get("initializationError"),
            "selectedName": status.get("selectedTextureName"), "arrayHeader": status.get("managedArrayHeaderBytes"),
            "indexReady": status.get("materialIndexReady"), "indexMatches": status.get("materialIndexMatches"),
            "indexCursor": status.get("materialIndexScanCursor"), "indexCount": status.get("materialIndexScanCount"),
            "lastRequest": status.get("lastControlRequest"), "entries": entries,
            "originalObservation": status.get("originalObservation")}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["status", "snapshot", "bind", "restore", "capture", "observe", "observe-scene", "observe-stop"])
    parser.add_argument("--pid", type=int, required=True)
    parser.add_argument("--name")
    parser.add_argument("--token")
    parser.add_argument("--source-sha")
    parser.add_argument("--evidence", type=Path)
    parser.add_argument("--tmp", type=Path, default=GAME_CHANNEL)
    args = parser.parse_args()
    args.tmp = request_channel(args.tmp)
    if args.evidence:
        args.evidence = evidence_path(args.evidence)
    status_path = args.tmp / "ufr-pc-textures.status.json"
    status = load(status_path)
    if status.get("pid") != args.pid:
        raise SystemExit("Status belongs to a different process; refusing a stale request")
    os.kill(args.pid, 0)
    if args.source_sha and status.get("sourceSHA256") != args.source_sha:
        raise SystemExit("Loaded source SHA differs from the expected build")
    name = args.name or status.get("selectedTextureName")
    if args.action != "status":
        if not name or name not in [entry["name"] for entry in status.get("entries", [])]:
            raise SystemExit("Provide an exact selected entry name present in this process")
        token = args.token or f"pc-{args.action}-{time.time_ns()}"
        if not 1 <= len(token) <= 40 or not all(c.isascii() and (c.isalnum() or c in "-_") for c in token):
            raise SystemExit("Token must contain 1..40 ASCII letters, digits, '-' or '_'")
        request_path = args.tmp / "ufr-pc-textures.request.json"
        previous = status.get("lastControlRequest", {})
        if previous.get("token") == token:
            raise SystemExit("Token was already used; provide a fresh token")
        request_started = time.time()
        atomic_json_exclusive(request_path, {"schema": "ufr.pc-textures.request.v1", "pid": args.pid,
                                             "name": name, "token": token, "action": args.action})
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            time.sleep(.15)
            status = load(status_path)
            if status.get("pid") != args.pid:
                raise SystemExit("Process changed while awaiting acknowledgement")
            acknowledged = status.get("lastControlRequest", {})
            if (acknowledged.get("token") == token and
                    acknowledged.get("timeUnixSeconds", 0) >= request_started):
                break
        else:
            raise SystemExit(f"No acknowledgement for {token}; request may still be pending")
    if args.evidence:
        args.evidence.parent.mkdir(parents=True, exist_ok=True)
        atomic_json(args.evidence, status)
    print(json.dumps(summary(status), ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
