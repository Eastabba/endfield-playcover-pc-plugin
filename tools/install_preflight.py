"""Read-only compatibility and process checks shared by the installers."""

import argparse
from pathlib import Path
import plistlib
import re
import subprocess


SUPPORTED_CLIENTS = {
    '1.5.3': '486C6D78-0F31-3E7E-A3AE-FAC26ED52CED',
    '1.6.3': '40B9C954-0207-3FD5-9E81-E387D087D480',
    '1.7.2': '0F92770A-6938-397F-A0F2-272E994BA286',
}


def require(condition, message):
    if not condition:
        raise SystemExit(message)


def validate_client(app, *, timeout=None):
    with (app / 'Info.plist').open('rb') as source:
        info = plistlib.load(source)
    require(isinstance(info, dict), 'Game Info.plist must contain a dictionary')
    bundle = info.get('CFBundleIdentifier')
    require(bundle == 'com.gryphline.endfield.ios', f'Unsupported game bundle: {bundle!r}')
    version = info.get('CFBundleShortVersionString')
    require(isinstance(version, str) and version in SUPPORTED_CLIENTS,
            f'Unsupported Endfield client version: {version!r}')
    require(info.get('CFBundleExecutable') == 'Endfield' and (app / 'Endfield').is_file(),
            'Game executable is missing or does not match Info.plist')
    unity = app / 'Frameworks/UnityFramework.framework/UnityFramework'
    require(unity.is_file(), f'Missing UnityFramework binary: {unity}')
    output = subprocess.run(['xcrun', 'dwarfdump', '--uuid', str(unity)], check=True,
                            capture_output=True, text=True, timeout=timeout).stdout
    arm64 = re.findall(r'^UUID: ([A-Fa-f0-9-]+) \(arm64\)(?: |$)', output, re.MULTILINE)
    require([uuid.upper() for uuid in arm64] == [SUPPORTED_CLIENTS[version]],
            f'Unsupported UnityFramework ARM64 UUID for {bundle} {version}: {arm64!r}')
    return bundle, version, SUPPORTED_CLIENTS[version]


def require_stopped(app):
    executable = (app / 'Endfield').resolve()
    # ps returns executable paths in the comm column. Compare exact paths so
    # similarly named apps and the invoking shell cannot count as the game.
    output = subprocess.run(['ps', '-ww', '-A', '-o', 'comm='], check=True,
                            capture_output=True, text=True).stdout
    running = any(Path(command).resolve() == executable
                  for command in output.splitlines() if command.startswith('/') and command.endswith('/Endfield'))
    require(not running, 'Game must be stopped before plugin replacement')


def plugin_target(app, name):
    require(name in {'libUnityFPSResolutionUnlocker.dylib', 'libUFRResolutionGuard.dylib'},
            f'Unrecognized plugin filename: {name!r}')
    framework_dir = app.resolve(strict=True) / 'Frameworks'
    require(framework_dir.is_dir() and not framework_dir.is_symlink(),
            'Frameworks must be a real directory in the game app')
    plugin_dir = framework_dir / 'UserPlugins'
    require(not plugin_dir.is_symlink() and (not plugin_dir.exists() or plugin_dir.is_dir()),
            'UserPlugins must be a real directory in the game app')
    target = plugin_dir / name
    require(not target.is_symlink() and (not target.exists() or target.is_file()),
            'Installed plugin must be a regular file')
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('app', type=Path)
    parser.add_argument('--plugin')
    args = parser.parse_args()
    try:
        if args.plugin:
            plugin_target(args.app, args.plugin)
        bundle, version, uuid = validate_client(args.app)
        require_stopped(args.app)
    except (OSError, ValueError, subprocess.SubprocessError, plistlib.InvalidFileException) as error:
        parser.exit(1, f'Endfield preflight failed: {error}\n')
    print(f'Client preflight passed: {bundle} {version}, UnityFramework ARM64 {uuid}')


if __name__ == '__main__':
    main()
