#!/usr/bin/env python3
"""Configure the Endfield Metal backend before launch, with exact file backups."""
import argparse
import datetime
import hashlib
import json
import mmap
import os
from pathlib import Path
import plistlib
import re
import stat
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
BUNDLE_ID = "com.gryphline.endfield.ios"
KEY = "metal-allow-ray-tracing"
SETTINGS = {
    "UFR_OBSERVE_ONLY": 0,
    "UFR_RT": 1,
    "UFR_RT_FORCE": 1,
    "UFR_RT_NATIVE_CAP": 0,
    "UFR_RT_MSL": 1,
}
PROFILES = {
    "performance": {"UFR_RT_TRACE": 0, "UFR_MTL": 0, "UFR_CAPTURE": 0,
                    "UFR_DEV": 0, "UFR_SHADER_DUMP": 0},
    "diagnostic": {"UFR_RT_TRACE": 1, "UFR_MTL": 1, "UFR_CAPTURE": 1,
                   "UFR_DEV": 1, "UFR_SHADER_DUMP": 1},
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def atomic_write(path, data, mode=0o644):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix=".ufr-rt-", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as output:
            output.write(data)
            output.flush()
            os.fsync(output.fileno())
        os.chmod(temporary, mode)
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def transaction(changes):
    before = {p: (p.read_bytes(), stat.S_IMODE(p.stat().st_mode)) if p.exists() else None
              for p in changes}
    completed = []
    try:
        for path, data in changes.items():
            mode = before[path][1] if before[path] else 0o644
            if data is None:
                path.unlink(missing_ok=True)
            else:
                atomic_write(path, data, mode)
            completed.append(path)
    except BaseException:
        for path in reversed(completed):
            old = before[path]
            if old:
                atomic_write(path, old[0], old[1])
            else:
                path.unlink(missing_ok=True)
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("status", "enable", "restore"), nargs="?", default="status")
    parser.add_argument("--app", type=Path, default=Path.home() / "Library/Containers/io.playcover.PlayCover/Applications" / (BUNDLE_ID + ".app"))
    parser.add_argument("--config", type=Path, default=Path.home() / "Library/Containers" / BUNDLE_ID / "Data/tmp/ufr-config.json")
    parser.add_argument("--backup-dir", type=Path, default=ROOT / ".ufr-backups")
    parser.add_argument("--profile", choices=tuple(PROFILES), default="performance")
    parser.add_argument("--fps", type=int, choices=range(1, 241), metavar="1..240",
                        help="Set the FPS target explicitly; otherwise preserve it (default 120).")
    args = parser.parse_args()
    app, config = args.app.resolve(), args.config.resolve()
    info = plistlib.loads((app / "Info.plist").read_bytes())
    if info.get("CFBundleIdentifier") != BUNDLE_ID:
        raise ValueError("This RT setup is verified for the Endfield international iOS bundle only.")
    executable_name = info.get("CFBundleExecutable", "")
    if not executable_name or Path(executable_name).name != executable_name:
        raise ValueError("Invalid game executable name")
    executable = str(app / executable_name)
    rows = subprocess.check_output(["ps", "-axo", "pid=,comm="], text=True).splitlines()
    running = [int(row.strip().split(None, 1)[0]) for row in rows
               if len(row.strip().split(None, 1)) == 2 and row.strip().split(None, 1)[1] == executable]
    boot = app / "Data/boot.config"
    old_boot = boot.read_bytes()
    settings = json.loads(config.read_bytes()) if config.exists() else {}
    if not isinstance(settings, dict):
        raise ValueError("ufr-config.json must be an object; original file preserved.")
    backup_root = args.backup_dir.resolve()
    tag = sha((str(app) + "\n" + str(config)).encode())[:16]
    state_path = backup_root / ("metal-rt-state-" + tag + ".json")
    state = json.loads(state_path.read_text()) if state_path.exists() else None
    if args.action == "status":
        values = re.findall(r"(?m)^\s*" + re.escape(KEY) + r"\s*=\s*(.*?)\s*$", old_boot.decode())
        print(json.dumps({"app": str(app), "gamePIDs": running, "bootValues": values,
                          "RTShaderMSL24": settings.get("UFR_RT_MSL", 0),
                          "UFR_RT_NATIVE_CAP": settings.get("UFR_RT_NATIVE_CAP", 0), "config": str(config),
                          "FPS": settings.get("UFR_FPS", 120), "MetalProbes": settings.get("UFR_MTL", 1),
                          "CaptureRequests": settings.get("UFR_CAPTURE", 0),
                          "restoreBackup": state.get("backup") if state and state.get("active") else None}, indent=2))
        return
    if running:
        raise ValueError(f"Game is running (PID {running}); fully quit before changing startup files.")
    if args.action == "restore":
        if not state or not state.get("active"):
            raise ValueError("No active RT setup backup for this app and config.")
        changes = {}
        for item in state["files"]:
            path = Path(item["path"])
            if not path.exists() or sha(path.read_bytes()) != item["enabledSHA256"]:
                raise ValueError(f"File changed after setup; preserving it: {path}")
            data = Path(item["backup"]).read_bytes() if item["existed"] else None
            if data is not None and sha(data) != item["originalSHA256"]:
                raise ValueError(f"Backup checksum mismatch: {item['backup']}")
            changes[path] = data
        state["active"] = False
        changes[state_path] = (json.dumps(state, indent=2) + "\n").encode()
        transaction(changes)
        print("Restored original boot.config and plugin configuration.")
        return
    unity = app / "Frameworks/UnityFramework.framework/UnityFramework"
    with unity.open("rb") as handle, mmap.mmap(handle.fileno(), 0, access=mmap.ACCESS_READ) as image:
        if image.find(KEY.encode() + b"\0") < 0:
            raise ValueError("UnityFramework does not contain the verified Metal startup option.")
    manifest = json.loads((ROOT / "build-manifest.json").read_text())
    plugin = app / "Frameworks/UserPlugins/libUnityFPSResolutionUnlocker.dylib"
    if sha(plugin.read_bytes()) != manifest["dylibSHA256"]:
        raise ValueError("Install the current verified build with ./install.sh first.")
    text = old_boot.decode()
    text = "".join(line for line in text.splitlines(keepends=True)
                   if not re.match(r"^\s*" + re.escape(KEY) + r"\s*=", line))
    new_boot = (text + ("" if text.endswith("\n") else "\n") + KEY + "=1\n").encode()
    settings.update(SETTINGS)
    settings.update(PROFILES[args.profile])
    settings.setdefault("UFR_FPS", 120)
    if args.fps is not None:
        settings["UFR_FPS"] = args.fps
    settings.setdefault("UFR_VSYNC", 0)
    settings.setdefault("UFR_SAMPLE_SECONDS", 60)
    new_config = (json.dumps(settings, indent=2, ensure_ascii=False) + "\n").encode()
    reuse_backup = bool(state and state.get("active") and all(
            Path(item["path"]).exists() and sha(Path(item["path"]).read_bytes()) == item["enabledSHA256"]
            for item in state["files"]))
    if (reuse_backup and new_boot == old_boot and new_config == config.read_bytes() and
            state.get("dylibSHA256") == manifest["dylibSHA256"]):
        print("RT startup options already installed; backup preserved: " + state["backup"])
        return
    backup = Path(state["backup"]) if reuse_backup else backup_root / (
        "metal-rt-" + datetime.datetime.now().strftime("%Y%m%d-%H%M%S") + "-" + str(os.getpid()))
    backup.mkdir(parents=True, exist_ok=reuse_backup)
    records = state["files"] if reuse_backup else []
    for name, path, data in (("boot.config", boot, new_boot), ("ufr-config.json", config, new_config)):
        if reuse_backup:
            record = next(item for item in records if item["path"] == str(path))
            record["enabledSHA256"] = sha(data)
            continue
        existed = path.exists()
        old = path.read_bytes() if existed else b""
        saved = backup / name
        if existed:
            atomic_write(saved, old, stat.S_IMODE(path.stat().st_mode))
        records.append({"path": str(path), "backup": str(saved), "existed": existed,
                        "originalSHA256": sha(old), "enabledSHA256": sha(data)})
    state = {"active": True, "app": str(app), "backup": str(backup), "files": records,
             "dylibSHA256": manifest["dylibSHA256"], "profile": args.profile}
    data = (json.dumps(state, indent=2) + "\n").encode()
    transaction({boot: new_boot, config: new_config, state_path: data, backup / "manifest.json": data})
    print("Installed metal-allow-ray-tracing=1 and RT shader MSL 2.4 configuration.")
    print("Backup: " + str(backup))
    print("Profile: " + args.profile + "; FPS target: " + str(settings["UFR_FPS"]))
    print("Restart the game; confirm the in-game RT switch and actual GPU activity.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError) as error:
        raise SystemExit(str(error))
