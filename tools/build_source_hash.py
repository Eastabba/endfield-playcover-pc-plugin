"""Fingerprint local compiler dependencies and assembler payloads."""

import hashlib
from pathlib import Path
import re
import shlex
import sys


def source_hash(root, depfile, inputs):
    root = root.resolve()
    rules = depfile.read_text().replace('\\\n', '').splitlines()
    paths = set(inputs)
    for rule in rules:
        target, separator, dependencies = rule.partition(':')
        if target != 'ufr' or not separator:
            raise ValueError(f'Unexpected Clang dependency rule: {rule}')
        paths.update(Path(name) for name in shlex.split(dependencies))
    for source in inputs:
        if source.suffix == '.S':
            paths.update(Path(name) for name in re.findall(
                r'^\s*\.incbin\s+"([^"]+)"', (root / source).read_text(), re.MULTILINE))

    local = set()
    for path in paths:
        resolved = (root / path).resolve()
        if resolved.is_relative_to(root):
            local.add(resolved.relative_to(root))
        elif not path.is_absolute():
            raise ValueError(f'Build input resolves outside the source tree: {path}')

    fingerprint = hashlib.sha256()
    for path in sorted(local):
        digest = hashlib.sha256()
        with (root / path).open('rb') as source:
            for block in iter(lambda: source.read(1024 * 1024), b''):
                digest.update(block)
        fingerprint.update(path.as_posix().encode() + b'\0' + digest.digest())
    return fingerprint.hexdigest()


if __name__ == '__main__':
    depfile, *inputs = map(Path, sys.argv[1:])
    print(source_hash(Path.cwd().resolve(), depfile, inputs))
