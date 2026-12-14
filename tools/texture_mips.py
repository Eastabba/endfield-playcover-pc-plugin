#!/usr/bin/env python3
"""Configure the opt-in existing-mip experiment without changing other settings."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile
from datetime import datetime, timezone

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_APP = Path.home() / "Library/Containers/io.playcover.PlayCover/Applications/com.gryphline.endfield.ios.app"
DEFAULT_CONFIG = Path.home() / "Library/Containers/com.gryphline.endfield.ios/Data/tmp/ufr-config.json"


def read_object(path):
    if not path.exists():
        return {}
    value = json.loads(path.read_text())
    if not isinstance(value, dict):
        raise ValueError(f"JSON must be an object: {path}")
    return value


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def atomic_write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix=".ufr-textures-", dir=path.parent)
    try:
        if path.exists():
            os.fchmod(fd, path.stat().st_mode & 0o777)
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def checked_plugin(app):
    info = plistlib.loads((app / "Info.plist").read_bytes())
    if info.get("CFBundleIdentifier") != "com.gryphline.endfield.ios":
        raise ValueError("This texture experiment is specific to the inspected Endfield client")
    manifest = read_object(ROOT / "build-manifest.json")
    plugin = app / "Frameworks/UserPlugins/libUnityFPSResolutionUnlocker.dylib"
    built = ROOT / plugin.name
    expected = manifest.get("dylibSHA256")
    if not expected or sha(built) != expected or sha(plugin) != expected:
        raise ValueError("Installed plugin differs from the current build; run ./build.sh and ./install.sh first")
    if b"texture mode=" not in plugin.read_bytes():
        raise ValueError("Installed plugin does not contain the texture feature")
    subprocess.run(["codesign", "--verify", "--strict", str(plugin)], check=True, capture_output=True)
    return info, expected


def pids(app, info):
    executable = str(app / info["CFBundleExecutable"])
    output = subprocess.check_output(["ps", "-axo", "pid=,comm="], text=True)
    return [int(parts[0]) for line in output.splitlines()
            if len(parts := line.strip().split(None, 1)) == 2 and parts[1] == executable]


def configure(config, changes, backup_root):
    current = read_object(config)
    updated = {**current, **changes}
    if updated == current:
        return None
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S.%fZ")
    backup = backup_root / f"textures-{stamp}-{os.getpid()}"
    backup.mkdir(parents=True)
    original = config.read_bytes() if config.exists() else b"{}\n"
    (backup / "ufr-config.json").write_bytes(original)
    atomic_write(config, (json.dumps(updated, ensure_ascii=False, indent=2) + "\n").encode())
    return backup


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["observe", "enable", "disable", "status", "snapshot"])
    parser.add_argument("--profile", choices=["high", "all"], default="high",
                        help="high: texture tier + mip limit + budget floor; all: additionally request every resident mip")
    parser.add_argument("--budget-mb", type=int, default=2048,
                        help="streaming budget floor, 0 preserves the game's budget (default: 2048)")
    parser.add_argument("--label", default="manual")
    parser.add_argument("--app", type=Path, default=DEFAULT_APP)
    parser.add_argument("--config", type=Path, default=DEFAULT_CONFIG)
    args = parser.parse_args()
    if not 0 <= args.budget_mb <= 16384:
        parser.error("--budget-mb must be between 0 and 16384")
    if not args.label.strip() or len(args.label) > 80 or "\n" in args.label or "\r" in args.label:
        parser.error("--label must be a single line of 1–80 characters")
    # disable remains usable if a client update replaced the app or plugin.
    if args.command == "disable":
        backup = configure(args.config, {"UFR_TEXTURE": 0}, ROOT / ".ufr-backups")
        print(json.dumps({"enabled": False, "backup": str(backup) if backup else None,
                          "restartRequired": True}, ensure_ascii=False, indent=2))
        return
    info, installed_sha = checked_plugin(args.app)
    running = pids(args.app, info)
    if args.command in ("observe", "enable"):
        changes = {"UFR_TEXTURE": 1 if args.command == "observe" else 2,
                   "UFR_TEXTURE_CODE": 1, "UFR_TEXTURE_BUDGET_MB": args.budget_mb,
                   "UFR_TEXTURE_FORCE_ALL": int(args.command == "enable" and args.profile == "all")}
        backup = configure(args.config, changes, ROOT / ".ufr-backups")
        print(json.dumps({"config": str(args.config), "settings": changes,
                          "backup": str(backup) if backup else None, "runningPIDs": running,
                          "restartRequired": True}, ensure_ascii=False, indent=2))
        return
    configured = read_object(args.config)
    runtime = read_object(args.config.parent / "ufr-textures.status.json")
    if args.command == "snapshot":
        if not running or runtime.get("pid") not in running or not runtime.get("mode"):
            raise ValueError("No running texture-enabled client has reported readiness; enable/observe and restart the game first")
        atomic_write(args.config.parent / "ufr-textures.request", (args.label + "\n").encode())
        print("Snapshot requested; the main thread will update ufr-textures.status.json (up to 256 texture samples).")
        return
    active = runtime.get("pid") in running
    print(json.dumps({"config": str(args.config), "configuredMode": configured.get("UFR_TEXTURE", 0),
                      "configuredForceAll": configured.get("UFR_TEXTURE_FORCE_ALL", 0),
                      "observeOnly": configured.get("UFR_OBSERVE_ONLY", 0),
                      "installedSHA256": installed_sha, "runningPIDs": running,
                      "runtimeIsCurrentProcess": active, "runtime": runtime or None},
                     ensure_ascii=False, indent=2))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f"Texture experiment: {error}", file=sys.stderr)
        sys.exit(1)
