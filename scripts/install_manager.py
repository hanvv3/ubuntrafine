#!/usr/bin/env python3
"""Dry-run-first, file-owned user and udev installation (Python stdlib only)."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import sys
import tempfile
import uuid

ROOT = Path(__file__).resolve().parents[1]
EXTENSION_UUID = 'ubuntrafine@hanvv3.github.com'
EXTENSION_FILES = ('extension.js', 'ufctlClient.js', 'brightnessController.js',
                   'quickSettingsLayout.js', 'metadata.json', 'stylesheet.css')


def exists(path):
    return path.exists() or path.is_symlink()


def fingerprint(path):
    if not exists(path):
        return None
    if path.is_symlink():
        return {'link': os.readlink(path)}
    if not path.is_file():
        raise ValueError(f'Expected file, found another object: {path}')
    return {'sha256': hashlib.sha256(path.read_bytes()).hexdigest(),
            'mode': stat.S_IMODE(path.stat().st_mode)}


def check_parents(path):
    for parent in path.parents:
        if parent.is_symlink():
            raise ValueError(f'Refusing symlink parent: {parent}')
        if parent.exists() and not parent.is_dir():
            raise ValueError(f'Parent is not a directory: {parent}')


def atomic_bytes(path, data, mode=0o600):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix='.ubuntrafine-', dir=path.parent)
    try:
        with os.fdopen(fd, 'wb') as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
            os.fchmod(stream.fileno(), mode)
        os.replace(temporary, path)
    finally:
        if os.path.lexists(temporary):
            os.unlink(temporary)


def restore(source, target):
    if source.is_symlink():
        temp = target.parent / ('.ubuntrafine-' + uuid.uuid4().hex)
        try:
            temp.symlink_to(os.readlink(source))
            os.replace(temp, target)
        finally:
            if exists(temp):
                temp.unlink()
    else:
        atomic_bytes(target, source.read_bytes(), stat.S_IMODE(source.stat().st_mode))


def absolute_env(name, fallback):
    value = Path(os.environ.get(name) or fallback).expanduser()
    if not value.is_absolute():
        raise ValueError(f'{name} must be absolute')
    return value


def run(args):
    system = args.action.startswith('udev-')
    installing = args.action in ('install', 'udev-install')
    if system:
        system_root = args.system_root.resolve()
        state = system_root / 'var/lib/ubuntrafine'
        destination = system_root / 'etc/udev/rules.d/70-ubuntrafine.rules'
        allowed = lambda p: p == destination
        manifest_path = state / 'udev-manifest.json'
    else:
        home = absolute_env('HOME', str(Path.home()))
        data = absolute_env('XDG_DATA_HOME', str(home / '.local/share'))
        state = absolute_env('XDG_STATE_HOME', str(home / '.local/state')) / 'ubuntrafine'
        helper = home / '.local/bin/ufctl'
        extension = data / 'gnome-shell/extensions' / EXTENSION_UUID
        allowed = lambda p: p == helper or (p != extension and extension in p.parents)
        manifest_path = state / 'install-manifest.json'
    check_parents(manifest_path)
    if state.is_symlink() or manifest_path.is_symlink():
        raise ValueError('State directory/manifest must not be a symlink')
    if args.apply and not system and os.geteuid() == 0:
        raise ValueError('Run the user installer as your normal login user, without sudo')
    if args.apply and system and system_root == Path('/') and os.geteuid() != 0:
        raise ValueError('udev installation needs root; inspect dry-run, then explicitly use sudo')
    if args.apply and installing and not system and not Path(args.helper).expanduser().is_file():
        raise ValueError(f'Build helper first or pass --helper: {args.helper}')
    production = {}
    if installing and not system:
        # Validate and read the complete production bundle before creating state,
        # locks, backups or destinations. A partial checkout is not installable.
        source_extension = ROOT / EXTENSION_UUID
        for name in EXTENSION_FILES:
            source = source_extension / name
            if source.is_symlink() or not source.is_file():
                raise ValueError(f'Missing or invalid required extension artifact: {source}')
            production[name] = source.read_bytes()
        metadata = json.loads(production['metadata.json'])
        if not isinstance(metadata, dict) or metadata.get('uuid') != EXTENSION_UUID:
            raise ValueError('Extension metadata uuid must match the installation UUID')
        for field in ('name', 'description'):
            if not isinstance(metadata.get(field), str) or not metadata[field].strip():
                raise ValueError(f'Extension metadata requires a nonempty {field}')
        versions = metadata.get('shell-version')
        if not isinstance(versions, list) or '46' not in versions or any(not isinstance(v, str) for v in versions):
            raise ValueError('Extension metadata must declare GNOME Shell 46 support')

    # Dry-run never creates a directory or a lock file.
    lock = None
    if args.apply:
        state.mkdir(parents=True, exist_ok=True, mode=0o700)
        lock_fd = os.open(state / '.install.lock', os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW, 0o600)
        lock = os.fdopen(lock_fd, 'w')
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    try:
        original_manifest = manifest_path.read_bytes() if manifest_path.exists() else None
        manifest = json.loads(original_manifest) if original_manifest else {
            'version': 1, 'files': [], 'createdDirectories': []}
        if manifest.get('version') != 1:
            raise ValueError('Unknown manifest version')
        records = {}
        for record in manifest['files']:
            path = Path(record['path'])
            if not path.is_absolute() or '..' in path.parts or not allowed(path):
                raise ValueError(f'Manifest path is outside installation destinations: {path}')
            check_parents(path)
            backup = record['backup']
            if backup is not None:
                backup_path = Path(backup)
                if len(backup_path.parts) != 2 or backup_path.parts[0] != 'backups' or '..' in backup_path.parts:
                    raise ValueError('Invalid backup path in manifest')
                check_parents(state / backup_path)
                if not exists(state / backup_path):
                    raise ValueError(f'Missing original backup: {state / backup_path}')
            if fingerprint(path) not in (None, record['installed']):
                raise ValueError(f'Managed file changed since installation; preserve/resolve it first: {path}')
            records[str(path)] = record
        payload = {}
        if installing:
            if system:
                payload[destination] = ((ROOT / 'packaging/70-ubuntrafine.rules').read_bytes(), 0o644)
            else:
                source_helper = Path(args.helper).expanduser().resolve()
                if source_helper.is_file():
                    payload[helper] = (source_helper.read_bytes(), 0o755)
                elif args.apply:
                    raise ValueError(f'Build helper first or pass --helper: {source_helper}')
                else:
                    print(f'Build required before --apply: {source_helper}')
                for name, content in production.items():
                    payload[extension / name] = (content, 0o644)
                payload[extension / 'install.json'] = ((json.dumps({
                    'version': 1, 'helperPath': str(helper)}, indent=2) + '\n').encode(), 0o644)
            for path in payload:
                check_parents(path)
                fingerprint(path)  # reject directory collisions before making changes
        paths = list(payload) if installing else [Path(p) for p in records]
        print(('APPLY' if args.apply else 'DRY RUN') + f': {args.action}')
        print(f'Manifest: {manifest_path}')
        for path in paths:
            record = records.get(str(path))
            if installing:
                backup_info = ' (original already backed up)' if record and record['backup'] else ''
                if record is None and exists(path):
                    backup_info = f' (back up existing file under {state / "backups"})'
                print(f'  Install {path}{backup_info}')
            else:
                print(f'  {"Restore original" if record["backup"] else "Remove managed file"}: {path}')
        if not system:
            print('udev is separate: scripts/install-udev.sh (dry-run; explicit sudo + --apply to install)')
        if not args.apply:
            print('No changes made. Add --apply to perform the listed actions.')
            return
        if not installing and not original_manifest:
            print('No installation manifest; nothing to remove.')
            return
        if installing and not system and not payload.get(helper):
            raise ValueError('Missing helper')
        # Snapshot all affected files for rollback if an operation raises an exception.
        with tempfile.TemporaryDirectory(prefix='transaction-', dir=state) as transaction:
            snapshots = {}
            for number, path in enumerate(paths):
                snapshot = Path(transaction) / str(number)
                if exists(path):
                    shutil.copy2(path, snapshot, follow_symlinks=False)
                    snapshots[path] = snapshot
                else:
                    snapshots[path] = None
            created = set(manifest['createdDirectories'])
            changed = []
            try:
                if installing:
                    for path, (content, mode) in payload.items():
                        record = records.get(str(path))
                        if record is None:
                            backup = None
                            if exists(path):
                                backup = 'backups/' + uuid.uuid4().hex
                                check_parents(state / backup)
                                (state / 'backups').mkdir(mode=0o700, exist_ok=True)
                                shutil.copy2(path, state / backup, follow_symlinks=False)
                            record = {'path': str(path), 'backup': backup}
                            records[str(path)] = record
                        for parent in path.parents:
                            if not parent.exists():
                                created.add(str(parent))
                        changed.append(path)
                        atomic_bytes(path, content, mode)
                        record['installed'] = fingerprint(path)
                    manifest['files'] = list(records.values())
                    manifest['createdDirectories'] = sorted(created)
                    atomic_bytes(manifest_path, (json.dumps(manifest, indent=2) + '\n').encode())
                else:
                    for path in paths:
                        changed.append(path)
                        backup = records[str(path)]['backup']
                        if backup:
                            path.parent.mkdir(parents=True, exist_ok=True)
                            restore(state / backup, path)
                        elif exists(path):
                            path.unlink()
                    manifest_path.unlink()
            except BaseException:
                for path in reversed(changed):
                    if snapshots[path]:
                        restore(snapshots[path], path)
                    elif exists(path):
                        path.unlink()
                raise
        if not installing:
            for record in records.values():
                if record['backup']:
                    (state / record['backup']).unlink()
            for directory in sorted(manifest['createdDirectories'], key=lambda p: len(Path(p).parts), reverse=True):
                # Only empty directories originally created by this installer are removed.
                directory = Path(directory)
                if any(directory == p.parent or directory in p.parents for p in paths):
                    try:
                        directory.rmdir()
                    except OSError:
                        pass
        print('Completed. ' + ('Reload udev rules and reconnect the monitor as documented.' if system else
                              'Log out/in if GNOME has already loaded this extension.'))
    finally:
        if lock:
            lock.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('install', 'uninstall', 'udev-install', 'udev-uninstall'))
    parser.add_argument('--apply', action='store_true', help='perform changes; default is dry-run')
    parser.add_argument('--helper', default=str(ROOT / 'build/ufctl/ufctl'), help='built helper source path')
    parser.add_argument('--system-root', type=Path, default=Path('/'),
                        help='udev staging root (default /); does not reload udev or use sudo')
    args = parser.parse_args()
    try:
        run(args)
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f'Error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
