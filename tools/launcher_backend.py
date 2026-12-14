#!/usr/bin/env python3
"""Read launcher state and atomically update UFR startup settings."""

import argparse
import datetime
import fcntl
import hashlib
import hmac
import json
import math
import os
from pathlib import Path
import plistlib
import re
import stat
import subprocess
import sys
import tempfile
import time

from install_preflight import plugin_target, validate_client


BUNDLE_ID = "com.gryphline.endfield.ios"
APP_NAME = BUNDLE_ID + ".app"
APPLICATIONS_RELATIVE = Path(
    "Library/Containers/io.playcover.PlayCover/Applications"
)
CONTAINER_RELATIVE = Path("Library/Containers") / BUNDLE_ID / "Data"
CONFIG_RELATIVE = CONTAINER_RELATIVE / "tmp/ufr-config.json"
FRAME_STATUS_RELATIVE = CONTAINER_RELATIVE / "tmp/ufr-frame.status.json"
SETTINGS_STATUS_RELATIVE = CONTAINER_RELATIVE / "tmp/ufr-fx-settings.status.json"
PREFERENCE_RELATIVE = (
    CONTAINER_RELATIVE / "Library/Application Support/UnityFPSResolutionUnlocker"
)
PREFERENCE_NAMES = {
    "fx": ("fx-settings.json", "ufr-fx-preference-v1"),
    "fg": ("frame-generation.json", "ufr-fg-preference-v1"),
}
PLUGIN_NAME = "libUnityFPSResolutionUnlocker.dylib"
LEGACY_INPUT_NAME = "libUnityDesktopMode.dylib"

DEFAULT_VALUES = {
    "foregroundFPS": 120,
    "backgroundFPS": 0,
    "producerFPS": 60,
    "frameGeneration": 0,
}
CONFIG_KEYS = {
    "foregroundFPS": "UFR_FPS",
    "backgroundFPS": "UFR_BACKGROUND_FPS",
    "producerFPS": "UFR_FG_PRODUCER_FPS",
    "frameGeneration": "UFR_FG",
}
VALUE_RANGES = {
    "foregroundFPS": (1, 240),
    "backgroundFPS": (0, 240),
    "producerFPS": (30, 90),
    "frameGeneration": (0, 2),
}

EMPTY_CONFIG_BYTES = b"{}\n"
EMPTY_REVISION = hashlib.sha256(EMPTY_CONFIG_BYTES).hexdigest()
RUNTIME_MAX_AGE_SECONDS = 10.0
MAX_JSON_BYTES = 8 * 1024 * 1024
MAX_PREFERENCE_BYTES = 1024
MAX_STDIN_BYTES = 64 * 1024


class LauncherError(ValueError):
    pass


def app_path(home):
    return Path(home).expanduser().absolute() / APPLICATIONS_RELATIVE / APP_NAME


def config_path(home):
    return Path(home).expanduser().absolute() / CONFIG_RELATIVE


def runtime_paths(home):
    root = Path(home).expanduser().absolute()
    return root / FRAME_STATUS_RELATIVE, root / SETTINGS_STATUS_RELATIVE


def preference_path(home, feature):
    try:
        name = PREFERENCE_NAMES[feature][0]
    except KeyError:
        raise LauncherError("unknown preference feature") from None
    return Path(home).expanduser().absolute() / PREFERENCE_RELATIVE / name


def _digest(data):
    return hashlib.sha256(data).hexdigest()


def _error_text(error):
    if isinstance(error, SystemExit):
        if isinstance(error.code, str):
            return error.code
        return "client preflight failed"
    text = str(error).strip()
    return text or error.__class__.__name__


def _client_snapshot(home):
    app = app_path(home)
    if not app.exists() and not app.is_symlink():
        return {
            "state": "missing",
            "version": None,
            "detail": "International PlayCover client is not installed",
        }
    if app.is_symlink() or not app.is_dir():
        return {
            "state": "unsupported",
            "version": None,
            "detail": "International PlayCover client path is not a real app directory",
        }
    try:
        _, version, _ = validate_client(app, timeout=5)
    except (SystemExit, OSError, ValueError, plistlib.InvalidFileException,
            subprocess.SubprocessError) as error:
        return {
            "state": "unsupported",
            "version": None,
            "detail": _error_text(error),
        }
    return {
        "state": "supported",
        "version": version,
        "detail": "Endfield {} international client".format(version),
    }


def _plugin_snapshot(home):
    app = app_path(home)
    if not app.is_dir() or app.is_symlink():
        return {"present": False, "legacyInputInstalled": False}
    try:
        target = plugin_target(app, PLUGIN_NAME)
    except (SystemExit, OSError, ValueError) as error:
        _error_text(error)
        return {"present": False, "legacyInputInstalled": False}
    plugin_dir = target.parent
    present = target.is_file() and not target.is_symlink()
    legacy = plugin_dir / LEGACY_INPUT_NAME
    legacy_present = legacy.is_file() and not legacy.is_symlink()
    return {"present": present, "legacyInputInstalled": legacy_present}


def _symlink_component(path, home):
    root = Path(home).expanduser().absolute()
    try:
        relative = path.relative_to(root)
    except ValueError:
        return True
    if root.is_symlink():
        return True
    current = root
    for part in relative.parts:
        current = current / part
        if current.is_symlink():
            return True
    return False


def _assert_no_symlinks(path, home, label):
    if _symlink_component(path, home):
        raise LauncherError("{} must not be a symlink".format(label))


def _read_regular(path, maximum):
    flags = os.O_RDONLY | getattr(os, "O_CLOEXEC", 0) | getattr(os, "O_NONBLOCK", 0)
    flags |= getattr(os, "O_NOFOLLOW", 0)
    try:
        descriptor = os.open(str(path), flags)
    except FileNotFoundError:
        return None, None
    try:
        info = os.fstat(descriptor)
        if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= maximum:
            raise LauncherError("{} must be a non-empty regular file".format(path))
        chunks = []
        remaining = maximum + 1
        while remaining:
            chunk = os.read(descriptor, min(65536, remaining))
            if not chunk:
                break
            chunks.append(chunk)
            remaining -= len(chunk)
        data = b"".join(chunks)
        if not data or len(data) > maximum:
            raise LauncherError("{} has an unexpected size".format(path))
        return data, info
    finally:
        os.close(descriptor)


def _reject_json_constant(value):
    raise ValueError("non-finite JSON number: {}".format(value))


def _parse_json(data):
    text = data.decode("utf-8")
    return json.loads(text, parse_constant=_reject_json_constant)


def _valid_int(value, low, high):
    return isinstance(value, int) and not isinstance(value, bool) and low <= value <= high


def _configuration_snapshot(home):
    path = config_path(home)
    raw = None
    try:
        _assert_no_symlinks(path, home, "configuration")
        raw, _ = _read_regular(path, MAX_JSON_BYTES)
    except (OSError, UnicodeError, LauncherError, ValueError):
        return {
            "state": "invalid",
            "revision": EMPTY_REVISION,
            "values": dict(DEFAULT_VALUES),
        }
    if raw is None:
        return {
            "state": "missing",
            "revision": EMPTY_REVISION,
            "values": dict(DEFAULT_VALUES),
        }
    revision = _digest(raw)
    try:
        document = _parse_json(raw)
    except (UnicodeError, ValueError):
        document = None
    if not isinstance(document, dict):
        return {
            "state": "invalid",
            "revision": revision,
            "values": dict(DEFAULT_VALUES),
        }
    values = dict(DEFAULT_VALUES)
    invalid = False
    for public_key, setting_key in CONFIG_KEYS.items():
        if setting_key not in document:
            continue
        value = document[setting_key]
        low, high = VALUE_RANGES[public_key]
        if not _valid_int(value, low, high):
            invalid = True
            continue
        values[public_key] = value
    return {
        "state": "invalid" if invalid else "ready",
        "revision": revision,
        "values": values,
    }


def _preference_snapshot(home, feature):
    path = preference_path(home, feature)
    schema = PREFERENCE_NAMES[feature][1]
    try:
        _assert_no_symlinks(path, home, "{} preference".format(feature.upper()))
        raw, _ = _read_regular(path, MAX_PREFERENCE_BYTES)
    except (OSError, UnicodeError, LauncherError, ValueError):
        return {"state": "invalid", "revision": _digest(b""), "enabled": None}
    if raw is None:
        return {"state": "missing", "revision": _digest(b""), "enabled": None}
    revision = _digest(raw)
    try:
        document = _parse_json(raw)
    except (UnicodeError, ValueError):
        document = None
    if (not isinstance(document, dict) or set(document) != {"schema", "enabled"}
            or document.get("schema") != schema
            or not isinstance(document.get("enabled"), bool)):
        return {"state": "invalid", "revision": revision, "enabled": None}
    return {
        "state": "saved",
        "revision": revision,
        "enabled": document["enabled"],
    }


def _app_root_for_executable(executable):
    path = Path(executable)
    parts = path.parts
    for index, part in enumerate(parts):
        if part.endswith(".app"):
            return Path(*parts[:index + 1])
    return None


def _verified_bundle_executable(command):
    app = _app_root_for_executable(command)
    if app is None or app.is_symlink() or not app.is_dir():
        return None
    try:
        info_path = app / ("Contents/Info.plist" if Path(command).parent == app / "Contents/MacOS"
                           and (app / "Contents/Info.plist").is_file() else "Info.plist")
        info_data, _ = _read_regular(info_path, MAX_JSON_BYTES)
        if info_data is None:
            return None
        info = plistlib.loads(info_data)
    except (OSError, ValueError, plistlib.InvalidFileException, LauncherError):
        return None
    if not isinstance(info, dict):
        return None
    name = info.get("CFBundleExecutable")
    if (info.get("CFBundleIdentifier") != BUNDLE_ID
            or not isinstance(name, str)
            or Path(name).name != name):
        return None
    actual = os.path.realpath(str(command))
    candidates = {
        os.path.realpath(str(app / name)),
        os.path.realpath(str(app / "Contents/MacOS" / name)),
    }
    return info if actual in candidates else None


def _scan_running_game_processes(home):
    expected = os.path.realpath(str(app_path(home) / "Endfield"))
    completed = subprocess.run(
        ["/bin/ps", "-ww", "-A", "-o", "pid=,comm="],
        check=True,
        capture_output=True,
        text=True,
        timeout=5,
    )
    processes = {}
    for line in completed.stdout.splitlines():
        parts = line.strip().split(None, 1)
        if len(parts) != 2 or not parts[0].isdigit():
            continue
        command = os.path.realpath(parts[1])
        if _verified_bundle_executable(command) is None:
            continue
        pid = int(parts[0])
        processes[pid] = {
            "pid": pid,
            "executable": command,
            "expected": command == expected,
        }
    return [processes[pid] for pid in sorted(processes)]


def running_game_processes(home):
    return _scan_running_game_processes(home)


def running_game_pids(home):
    return [item["pid"] for item in running_game_processes(home)]


def process_start_epoch(pid):
    environment = dict(os.environ)
    environment.update({"LC_ALL": "C", "LANG": "C"})
    completed = subprocess.run(
        ["/bin/ps", "-p", str(pid), "-o", "lstart="],
        check=True,
        capture_output=True,
        text=True,
        env=environment,
        timeout=5,
    )
    value = " ".join(completed.stdout.split())
    parsed = datetime.datetime.strptime(value, "%a %b %d %H:%M:%S %Y")
    return time.mktime(parsed.timetuple())


def _optional_int(document, key):
    value = document.get(key)
    return value if isinstance(value, int) and not isinstance(value, bool) else None


def _optional_bool(document, key):
    value = document.get(key)
    return value if isinstance(value, bool) else None


def _optional_float(document, key):
    value = document.get(key)
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return None
    value = float(value)
    return value if math.isfinite(value) else None


def _source_hash(document):
    value = document.get("sourceSHA256")
    if isinstance(value, str) and re.fullmatch(r"[0-9a-fA-F]{64}", value):
        return value.lower()
    return None


def _presented_hz(frame):
    presentations = frame.get("displayPresentation")
    if not isinstance(presentations, list):
        return None
    layers = []
    for layer in presentations:
        if not isinstance(layer, dict):
            continue
        presented_frames = _optional_int(layer, "presentedFrames")
        if presented_frames is not None and presented_frames >= 0:
            layers.append((presented_frames, layer))
    if not layers:
        return None
    _, selected = max(layers, key=lambda item: item[0])
    interval_count = _optional_int(selected, "recentIntervalCount")
    window_seconds = _optional_float(selected, "recentWindowSeconds")
    rate = _optional_float(selected, "recentRateHz")
    if (interval_count is None or interval_count <= 0
            or window_seconds is None or window_seconds <= 0
            or rate is None or rate <= 0):
        return None
    return rate


def _runtime_snapshot(home, pids, now):
    if len(pids) != 1:
        return {"frame": None, "settings": None}
    pid = pids[0]
    try:
        started = process_start_epoch(pid)
        frame_path, settings_path = runtime_paths(home)
        _assert_no_symlinks(frame_path, home, "frame runtime status")
        _assert_no_symlinks(settings_path, home, "settings runtime status")
        frame_raw, frame_info = _read_regular(frame_path, MAX_JSON_BYTES)
        settings_raw, settings_info = _read_regular(settings_path, MAX_JSON_BYTES)
    except (OSError, ValueError, subprocess.SubprocessError, LauncherError):
        return {"frame": None, "settings": None}
    if frame_raw is None or settings_raw is None:
        return {"frame": None, "settings": None}
    for info in (frame_info, settings_info):
        age = now - info.st_mtime
        if info.st_mtime < started or age < 0 or age > RUNTIME_MAX_AGE_SECONDS:
            return {"frame": None, "settings": None}
    try:
        frame = _parse_json(frame_raw)
        settings = _parse_json(settings_raw)
    except (UnicodeError, ValueError):
        return {"frame": None, "settings": None}
    if not isinstance(frame, dict) or not isinstance(settings, dict):
        return {"frame": None, "settings": None}
    if _optional_int(frame, "pid") != pid or _optional_int(settings, "pid") != pid:
        return {"frame": None, "settings": None}
    frame_source = _source_hash(frame)
    settings_source = _source_hash(settings)
    if frame_source is None or settings_source is None or frame_source != settings_source:
        return {"frame": None, "settings": None}

    page = settings.get("page")
    return {
        "frame": {
            "sourceSHA256": frame_source,
            "foregroundFPS": _optional_int(frame, "foregroundTargetFrameRate"),
            "targetFPS": _optional_int(frame, "targetFrameRateCurrent"),
            "unityFocus": _optional_int(frame, "unityFocus"),
            "backgroundLimit": _optional_int(frame, "backgroundFrameRateLimit"),
            "presentedHz": _presented_hz(frame),
        },
        "settings": {
            "spatialRequested": _optional_bool(settings, "requestedEnabled"),
            "spatialActive": _optional_bool(settings, "controllerActive"),
            "frameGenerationRequested": _optional_bool(settings, "frameGenerationEnabled"),
            "frameGenerationMode": _optional_int(settings, "frameGenerationControllerMode"),
            "page": page if isinstance(page, str) else None,
        },
    }


def status(home, now=None):
    root = Path(home).expanduser().absolute()
    current = time.time() if now is None else float(now)
    try:
        processes = running_game_processes(root)
        game_state = (
            "stopped" if not processes
            else "running" if len(processes) == 1
            else "ambiguous"
        )
    except (OSError, ValueError, plistlib.InvalidFileException,
            subprocess.SubprocessError, LauncherError):
        processes = []
        game_state = "unknown"
    game_pid = processes[0]["pid"] if len(processes) == 1 else None
    runtime_pids = (
        [game_pid]
        if len(processes) == 1 and processes[0].get("expected")
        else []
    )
    return {
        "client": _client_snapshot(root),
        "plugin": _plugin_snapshot(root),
        "game": {"state": game_state, "pid": game_pid},
        "configuration": _configuration_snapshot(root),
        "fxPreference": _preference_snapshot(root, "fx"),
        "fgPreference": _preference_snapshot(root, "fg"),
        "runtime": _runtime_snapshot(root, runtime_pids, current),
    }


def _require_supported(home):
    client = _client_snapshot(home)
    if client["state"] != "supported":
        raise LauncherError("a supported international client is required")
    return client


def _require_stopped(home):
    try:
        processes = running_game_processes(home)
    except (OSError, ValueError, plistlib.InvalidFileException,
            subprocess.SubprocessError, LauncherError) as error:
        raise LauncherError("could not verify that the game is stopped") from error
    if processes:
        raise LauncherError("all shared-bundle running game instances must be stopped")


def _ensure_real_parent(path, home, label):
    parent = path.parent
    _assert_no_symlinks(parent, home, label + " parent")
    try:
        parent.mkdir(parents=True, exist_ok=True)
    except OSError as error:
        raise LauncherError("could not create {} parent".format(label)) from error
    _assert_no_symlinks(parent, home, label + " parent")
    if not parent.is_dir():
        raise LauncherError("{} parent must be a directory".format(label))


def _atomic_write(
        path,
        data,
        home,
        label,
        expected_revision=None,
        missing_revision=EMPTY_REVISION,
        maximum=MAX_JSON_BYTES,
        before_commit=None):
    _ensure_real_parent(path, home, label)
    _assert_no_symlinks(path, home, label)
    mode = 0o600
    try:
        existing = path.lstat()
    except FileNotFoundError:
        existing = None
    if existing is not None:
        if not stat.S_ISREG(existing.st_mode):
            raise LauncherError("{} must be a regular file".format(label))
        mode = stat.S_IMODE(existing.st_mode)
    descriptor, temporary = -1, None
    try:
        if data is not None:
            descriptor, temporary = tempfile.mkstemp(prefix=".ufr-launcher-", dir=str(path.parent))
            os.fchmod(descriptor, mode)
            with os.fdopen(descriptor, "wb") as stream:
                descriptor = -1
                stream.write(data)
                stream.flush()
                os.fsync(stream.fileno())
        def verify_revision():
            current, _ = _read_regular(path, maximum)
            current_revision = missing_revision if current is None else _digest(current)
            if not hmac.compare_digest(expected_revision, current_revision):
                raise LauncherError("{} changed after revision check".format(label))

        _assert_no_symlinks(path, home, label)
        flags = os.O_RDONLY | os.O_DIRECTORY | getattr(os, "O_NOFOLLOW_ANY", os.O_NOFOLLOW)
        # Normalize system aliases such as /var for the home prefix only.
        directory_path = home.resolve() / path.parent.relative_to(home)
        directory = os.open(str(directory_path), flags)
        try:
            try:
                fcntl.flock(directory, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError as error:
                raise LauncherError("another launcher is saving in this directory") from error
            if expected_revision is not None:
                verify_revision()
            if before_commit is not None:
                before_commit()
            if expected_revision is not None:
                verify_revision()
            if not os.path.samestat(os.fstat(directory), path.parent.stat()):
                raise LauncherError("{} directory changed while saving".format(label))
            if temporary is None:
                os.unlink(path.name, dir_fd=directory)
            else:
                os.replace(Path(temporary).name, path.name, src_dir_fd=directory, dst_dir_fd=directory)
                temporary = None
            try:
                os.fsync(directory)
            except OSError:
                pass
        finally:
            os.close(directory)
    finally:
        if descriptor >= 0:
            os.close(descriptor)
        if temporary is not None and os.path.exists(temporary):
            os.unlink(temporary)


def _validate_change_keys(request, include_revision=True):
    if not isinstance(request, dict):
        raise LauncherError("stdin JSON must be an object")
    allowed = set(CONFIG_KEYS)
    if include_revision:
        allowed.add("revision")
        revision = request.get("revision")
        if not isinstance(revision, str) or not revision:
            raise LauncherError("revision must be a non-empty string")
    unknown = set(request) - allowed
    if unknown:
        raise LauncherError("unknown request keys: {}".format(", ".join(sorted(unknown))))
    for key in CONFIG_KEYS:
        if key not in request:
            continue
        low, high = VALUE_RANGES[key]
        if not _valid_int(request[key], low, high):
            raise LauncherError("{} is outside its supported range".format(key))


def _json_document(document):
    try:
        data = (json.dumps(
            document,
            ensure_ascii=False,
            separators=(",", ":"),
            allow_nan=False,
        ) + "\n").encode("utf-8")
    except (TypeError, ValueError) as error:
        raise LauncherError("configuration is not valid JSON data") from error
    if len(data) > MAX_JSON_BYTES:
        raise LauncherError("configuration exceeds the maximum size after editing")
    return data


def save_config(home, request):
    root = Path(home).expanduser().absolute()
    _require_supported(root)
    _validate_change_keys(request)
    _assert_no_symlinks(config_path(root), root, "configuration")
    snapshot = _configuration_snapshot(root)
    if snapshot["state"] == "invalid":
        raise LauncherError("configuration is invalid and cannot be updated")
    if not hmac.compare_digest(request["revision"], snapshot["revision"]):
        raise LauncherError("configuration revision is stale")

    path = config_path(root)
    _require_stopped(root)
    try:
        raw, _ = _read_regular(path, MAX_JSON_BYTES)
        current_revision = EMPTY_REVISION if raw is None else _digest(raw)
        if not hmac.compare_digest(current_revision, snapshot["revision"]):
            raise LauncherError("configuration changed while saving")
        document = {} if raw is None else _parse_json(raw)
    except (OSError, UnicodeError, ValueError, LauncherError) as error:
        if isinstance(error, LauncherError):
            raise
        raise LauncherError("configuration changed while saving") from error
    if not isinstance(document, dict):
        raise LauncherError("configuration must contain a JSON object")

    updated = dict(document)
    for public_key, setting_key in CONFIG_KEYS.items():
        if public_key in request:
            updated[setting_key] = request[public_key]
    if updated != document:
        _atomic_write(
            path,
            _json_document(updated),
            root,
            "configuration",
            expected_revision=snapshot["revision"],
            maximum=MAX_JSON_BYTES,
            before_commit=lambda: _require_stopped(root),
        )
    return status(root)


def save_preference(home, request):
    root = Path(home).expanduser().absolute()
    _require_supported(root)
    if not isinstance(request, dict):
        raise LauncherError("stdin JSON must be an object")
    if set(request) != {"feature", "enabled", "revision"}:
        raise LauncherError("preference request requires feature, enabled and revision")
    feature = request.get("feature")
    if feature not in PREFERENCE_NAMES:
        raise LauncherError("feature must be 'fx' or 'fg'")
    enabled = request["enabled"]
    if enabled is not None and not isinstance(enabled, bool):
        raise LauncherError("enabled must be a boolean or null")
    revision = request.get("revision")
    if not isinstance(revision, str) or not revision:
        raise LauncherError("revision must be a non-empty string")

    _assert_no_symlinks(
        preference_path(root, feature),
        root,
        "{} preference".format(feature.upper()),
    )
    current = _preference_snapshot(root, feature)
    if current["state"] == "invalid":
        raise LauncherError("{} preference is invalid".format(feature.upper()))
    if not hmac.compare_digest(revision, current["revision"]):
        raise LauncherError("{} preference revision is stale".format(feature.upper()))
    _require_stopped(root)
    if enabled is None and current["state"] == "missing":
        return status(root)
    schema = PREFERENCE_NAMES[feature][1]
    document = {"schema": schema, "enabled": enabled}
    encoded = None if enabled is None else json.dumps(document, separators=(",", ":")).encode("utf-8") + b"\n"
    _atomic_write(
        preference_path(root, feature),
        encoded,
        root,
        "{} preference".format(feature.upper()),
        expected_revision=current["revision"],
        missing_revision=_digest(b""),
        maximum=MAX_PREFERENCE_BYTES,
        before_commit=lambda: _require_stopped(root),
    )
    return status(root)


def _read_stdin_object():
    stream = getattr(sys.stdin, "buffer", sys.stdin)
    raw = stream.read(MAX_STDIN_BYTES + 1)
    if isinstance(raw, str):
        raw = raw.encode("utf-8")
    if not raw or len(raw) > MAX_STDIN_BYTES:
        raise LauncherError("stdin JSON must contain at most 65536 bytes")
    try:
        document = json.loads(
            raw.decode("utf-8"),
            parse_constant=_reject_json_constant,
        )
    except (UnicodeError, ValueError) as error:
        raise LauncherError("stdin contains invalid JSON") from error
    if not isinstance(document, dict):
        raise LauncherError("stdin JSON must be an object")
    return document


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--home",
        type=Path,
        default=Path.home(),
        help="user home containing PlayCover's fixed international container",
    )
    parser.add_argument("action", choices=["status", "save", "preference"])
    arguments = parser.parse_args(argv)
    try:
        if arguments.action == "status":
            result = status(arguments.home)
        elif arguments.action == "save":
            result = save_config(arguments.home, _read_stdin_object())
        else:
            result = save_preference(arguments.home, _read_stdin_object())
    except (LauncherError, OSError, subprocess.SubprocessError) as error:
        parser.exit(1, "launcher-backend: {}\n".format(error))
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    main()
