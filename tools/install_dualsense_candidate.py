#!/usr/bin/env python3
"""Install a verified plugin atomically, with independent backup and VFS proof."""
import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import zipfile

from install_preflight import plugin_target, require, require_stopped, validate_client
from install_plugin_transaction import stage_plugin

ROOT = Path(__file__).resolve().parents[1]
APP = Path.home() / 'Library/Containers/io.playcover.PlayCover/Applications/com.gryphline.endfield.ios.app'
EVIDENCE = ROOT / 'validation/20261018-dualsense-pcm/hardware-path'
VFS_SHA256 = 'd42c9c5c2f43188c841e875b76055f1795a33602a17f33949b38047f15cf01f8'


def proof(path):
    sha = hashlib.sha256()
    with path.open('rb') as source:
        stat = os.fstat(source.fileno())
        for block in iter(lambda: source.read(1024 * 1024), b''):
            sha.update(block)
    return dict(path=str(path), bytes=stat.st_size, sha256=sha.hexdigest(),
                inode=stat.st_ino, nlink=stat.st_nlink, device=stat.st_dev)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('expected_sha256')
    parser.add_argument('candidate', nargs='?')
    parser.add_argument('manifest', nargs='?')
    parser.add_argument('--plugin', choices=('libUnityFPSResolutionUnlocker.dylib', 'libUFRResolutionGuard.dylib'),
                        default='libUnityFPSResolutionUnlocker.dylib')
    parser.add_argument('--evidence-dir', type=Path, default=EVIDENCE)
    parser.add_argument('--ipa', type=Path, default=None,
                        help='verified decrypted IPA used for the critical VFS byte-equality check')
    parser.add_argument('--vfs-backup', type=Path, default=None,
                        help='independent, already-verified copy of the critical VFS file; mutually exclusive with --ipa')
    args = parser.parse_args()
    if bool(args.candidate) != bool(args.manifest):
        parser.error('Supply both the candidate and its manifest')
    if args.ipa and args.vfs_backup:
        parser.error('Supply only one of --ipa or --vfs-backup')
    client = validate_client(APP)
    require_stopped(APP)
    target = plugin_target(APP, args.plugin)
    require(not args.evidence_dir.resolve().is_relative_to(APP.resolve()),
            'Evidence must be stored outside the game app')
    candidate = Path(args.candidate) if args.candidate else ROOT / target.name
    critical = APP / 'Data/Raw/VFS/07A1BB91/1ECB8B66C1CFFAFC0592888242CA7564.chk'
    stamp = datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    default_manifest = 'resolution-guard-build-manifest.json' if args.plugin == 'libUFRResolutionGuard.dylib' else 'build-manifest.json'
    manifest_path = Path(args.manifest) if args.manifest else ROOT / default_manifest
    manifest = json.loads(manifest_path.read_bytes())
    before = dict(at=stamp, target=proof(target), criticalVFS=proof(critical), candidate=proof(candidate))
    require(before['target']['sha256'] == args.expected_sha256, 'Installed plugin changed unexpectedly')
    require(before['candidate']['sha256'] == manifest['dylibSHA256'], 'Candidate SHA-256 does not match the manifest')
    require(before['criticalVFS']['bytes'] == 99058, 'Critical VFS size mismatch')
    require(before['criticalVFS']['sha256'] == VFS_SHA256, 'Critical VFS SHA-256 mismatch')
    subprocess.run(['codesign', '--verify', '--strict', str(candidate)], check=True)
    entry = None
    source_proof = None
    if args.vfs_backup:
        backup_source = proof(args.vfs_backup)
        require(args.vfs_backup.resolve() != critical.resolve(),
                'VFS backup must be independent of the installed target')
        require(backup_source['bytes'] == 99058 and backup_source['sha256'] == VFS_SHA256,
                'VFS backup size or SHA-256 mismatch')
        require(backup_source['nlink'] == 1, 'VFS backup must not be a hard link to another file')
        require(args.vfs_backup.read_bytes() == critical.read_bytes(), 'Verified VFS backup differs from installed VFS')
        source_proof = {'type': 'verified-vfs-backup', 'backup': backup_source, 'byteEqual': True}
    else:
        require(args.ipa is not None, 'Specify --ipa <path-to-ipa> or --vfs-backup <path>')
        ipa_path = args.ipa
        entry = 'Payload/Endfield.app/' + str(critical.relative_to(APP))
        with zipfile.ZipFile(ipa_path) as archive:
            require(archive.read(entry) == critical.read_bytes(), 'Critical VFS differs from original IPA')
        source_proof = {'type': 'verified-decrypted-ipa', 'ipaPath': str(ipa_path), 'entry': entry, 'byteEqual': True}
    args.evidence_dir.mkdir(parents=True, exist_ok=True)
    (args.evidence_dir / f'install-{stamp}-before.json').write_text(json.dumps(before, indent=2)+'\n')
    backup = ROOT / '.ufr-backups' / ('installed-'+stamp)
    backup.mkdir(parents=True)
    backup_file = backup / target.name
    shutil.copy2(target, backup_file)
    saved = proof(backup_file)
    require(saved['sha256'] == before['target']['sha256'] and saved['nlink'] == 1,
            'Backup differs from the installed plugin or is hard-linked')
    require((saved['device'], saved['inode']) != (before['target']['device'], before['target']['inode']),
            'Plugin backup must be a separate file')
    with stage_plugin(APP, args.plugin, candidate) as stage:
        require(proof(critical) == before['criticalVFS'], 'Critical VFS changed while staging the candidate')
        previous = before['target']
        previous_id = f"{previous['device']}:{previous['inode']}:{previous['bytes']}"
        stage.commit(manifest['dylibSHA256'], previous_id, previous['sha256'], client)
    after = dict(at=stamp, target=proof(target), criticalVFS=proof(critical), sourceProof=source_proof,
                 codesignStrict=True, manifest=manifest, backup=proof(backup_file))
    require(after['target']['sha256'] == manifest['dylibSHA256'] and after['target']['nlink'] == 1,
            f'Installed plugin verification failed. Preserved backup: {backup_file}')
    require(after['criticalVFS'] == before['criticalVFS'], 'Critical VFS changed during plugin replacement')
    subprocess.run(['codesign', '--verify', '--strict', str(target)], check=True)
    (args.evidence_dir / f'install-{stamp}-after.json').write_text(json.dumps(after, indent=2)+'\n')
    deployed_manifest = 'deployed-resolution-guard-manifest.json' if args.plugin == 'libUFRResolutionGuard.dylib' else 'deployed-build-manifest.json'
    (args.evidence_dir / deployed_manifest).write_text(json.dumps(manifest, indent=2)+'\n')
    print(json.dumps(after, indent=2))


if __name__ == '__main__':
    main()
