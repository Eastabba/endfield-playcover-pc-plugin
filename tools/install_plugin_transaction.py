"""Stage a signed plugin and commit it relative to the same open directory."""

import argparse
from contextlib import ExitStack, contextmanager
import errno
import hashlib
import os
from pathlib import Path
import shutil
import stat
import subprocess
import uuid

from install_preflight import plugin_target, require, require_stopped, validate_client


def open_directory(stack, path, *, parent=None):
    descriptor = os.open(path, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW, dir_fd=parent)
    stack.callback(os.close, descriptor)
    return descriptor


def file_identity(info):
    return f'{info.st_dev}:{info.st_ino}:{info.st_size}'


def unchanged(before, current):
    return (os.path.samestat(before, current) and before.st_size == current.st_size and
            before.st_mtime_ns == current.st_mtime_ns and before.st_ctime_ns == current.st_ctime_ns)


def checked_hash(directory, name):
    flags = os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK
    with os.fdopen(os.open(name, flags, dir_fd=directory), 'rb') as source:
        info = os.fstat(source.fileno())
        require(stat.S_ISREG(info.st_mode), 'Plugin input must be a regular file')
        sha = hashlib.sha256()
        for chunk in iter(lambda: source.read(1024 * 1024), b''):
            sha.update(chunk)
        return info, sha.hexdigest()


def open_staging_file(directory, parent_path, name):
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW
    try:
        return os.open(name, flags, 0o600, dir_fd=directory)
    except OSError as error:
        parent = os.fstat(directory)
        errno_name = errno.errorcode.get(error.errno, 'UNKNOWN')
        detail = (f'create plugin staging file failed ({errno_name} {error.errno}, '
                  f'{error.strerror}); parent mode={stat.S_IMODE(parent.st_mode):04o}, '
                  f'owner={parent.st_uid}:{parent.st_gid}, effective user={os.geteuid()}:{os.getegid()}')
        if error.errno == errno.EPERM:
            detail += '; inspect matching macOS System Policy or sandbox events'
        raise OSError(error.errno, detail, str(parent_path / name)) from error


class StagedPlugin:
    def __init__(self, app, target, directory, temporary):
        self.app = app
        self.target = target
        self.directory = directory
        self.temporary = temporary

    def verify_directory(self):
        current = plugin_target(self.app, self.target.name).parent.stat()
        opened = os.fstat(self.directory)
        require(os.path.samestat(current, opened), 'Plugin directory changed during installation')

    def installed_info(self):
        try:
            return os.stat(self.target.name, dir_fd=self.directory, follow_symlinks=False)
        except FileNotFoundError:
            return None

    def commit(self, expected_sha, original_id, original_sha, client):
        info, digest = checked_hash(self.directory, self.temporary)
        require(info.st_nlink == 1 and digest == expected_sha, 'Staged plugin differs from its manifest')
        self.verify_directory()
        subprocess.run(['codesign', '--verify', '--strict', str(self.target.with_name(self.temporary))], check=True)
        if original_id:
            installed, installed_sha = checked_hash(self.directory, self.target.name)
            require(file_identity(installed) == original_id and installed_sha == original_sha,
                    'Installed plugin changed while staging the candidate')
        else:
            installed = None
        require(validate_client(self.app) == client, 'Client changed while staging the candidate')
        require_stopped(self.app)
        self.verify_directory()
        current = os.stat(self.temporary, dir_fd=self.directory, follow_symlinks=False)
        require(stat.S_ISREG(current.st_mode) and unchanged(info, current),
                'Staged plugin changed before replacement')
        current = self.installed_info()
        if installed is not None:
            require(current is not None and unchanged(installed, current),
                    'Installed plugin changed before replacement')
        else:
            require(current is None, 'A plugin appeared during staging. Retry to back it up first.')
        os.replace(self.temporary, self.target.name, src_dir_fd=self.directory, dst_dir_fd=self.directory)


@contextmanager
def stage_plugin(app, name, source, *, create_directory=False):
    target = plugin_target(app, name)
    with ExitStack() as stack:
        root = open_directory(stack, app.resolve(strict=True))
        frameworks = open_directory(stack, 'Frameworks', parent=root)
        if create_directory:
            try:
                os.mkdir('UserPlugins', dir_fd=frameworks)
            except FileExistsError:
                pass
        directory = open_directory(stack, 'UserPlugins', parent=frameworks)
        temporary = f'.ufr-install-{uuid.uuid4().hex}.dylib'
        stage = StagedPlugin(app, target, directory, temporary)
        stage.verify_directory()
        with source.open('rb') as original:
            source_size = os.fstat(original.fileno()).st_size
            space = os.fstatvfs(directory)
            available = space.f_bavail * space.f_frsize
            if available < source_size:
                raise OSError(errno.ENOSPC,
                              f'Plugin staging needs {source_size} bytes, with {available} bytes available',
                              str(target.parent))
            descriptor = open_staging_file(directory, target.parent, temporary)
            try:
                with os.fdopen(descriptor, 'wb') as destination:
                    shutil.copyfileobj(original, destination, length=1024 * 1024)
                    os.fchmod(destination.fileno(), 0o755)
                yield stage
            finally:
                try:
                    os.unlink(temporary, dir_fd=directory)
                except FileNotFoundError:
                    pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('app', type=Path)
    parser.add_argument('name')
    parser.add_argument('source', type=Path)
    parser.add_argument('expected_sha')
    parser.add_argument('original_id')
    parser.add_argument('original_sha')
    args = parser.parse_args()
    try:
        client = validate_client(args.app)
        require_stopped(args.app)
        with stage_plugin(args.app, args.name, args.source, create_directory=True) as stage:
            stage.commit(args.expected_sha, args.original_id, args.original_sha, client)
    except (OSError, subprocess.SubprocessError) as error:
        parser.exit(1, f'Could not install {args.name}: {error}\n')


if __name__ == '__main__':
    main()
