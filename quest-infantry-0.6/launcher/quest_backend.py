"""Windows backend for the launcher's original BF2 standalone installation."""
import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
TOOLS = HERE / 'tools' if (HERE / 'tools').is_dir() else HERE.parent
sys.path.insert(0, str(TOOLS))
if not (TOOLS / 'adb_bridge.py').exists():
    sys.path.append(str(TOOLS.parent / 'quest-prototype'))
import adb_bridge as adb
from runtime_payload import discover_source_levels, runtime_assets

APK = 'BF2-Quest-Standalone-0.7.apk'
CORE = ('Common_client.zip', 'Common_server.zip', 'Objects_client.zip', 'Objects_server.zip',
        'Fonts_client.zip', 'Menu_client.zip', 'Menu_server.zip', 'Movies/menu.bik',
        'Movies/menu_loggedin.bik', 'Settings/ServerSettings.con', 'AI/BotNames.ai',
        'python/game/scoringCommon.py', 'python/game/gamemodes/gpm_cq.py')


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def qualification_identity(report):
    inputs = {key: report[key] for key in ('candidate', 'apkSha256', 'arm64LibrarySha256', 'payload', 'payloadManifestSha256')}
    inputs['mapExporterSha256'] = report['desktopExecutables']['map_export']
    if report.get('qualifiedImporter'):
        inputs['importerManifestSha256'] = report['qualifiedImporter']['manifestSha256']
    return hashlib.sha256(json.dumps(inputs, sort_keys=True).encode('utf-8')).hexdigest()


def read_json(path):
    return json.loads(path.read_text(encoding='utf-8'))


def write_json(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile('w', dir=path.parent, delete=False, encoding='utf-8') as f:
        json.dump(data, f, indent=2)
    Path(f.name).replace(path)


def source(game, *, base_only=False):
    game = game.expanduser().resolve()
    if (game / 'mods/bf2').is_dir():
        game = game / 'mods/bf2'
    if game.name.casefold() != 'bf2' or not game.is_dir():
        raise ValueError('Select your Battlefield 2 installation or its mods/bf2 folder.')
    missing = [name for name in CORE if not (game / name).is_file()]
    if missing:
        raise ValueError('Original Battlefield 2 files are missing: ' + ', '.join(missing))
    maps = discover_source_levels(game, base_only=base_only)
    if not maps:
        raise ValueError('No supported original BF2 single-player maps found in the selected installation.')
    return game, maps


def source_stamp(game, maps):
    paths = {game / name for name in CORE}
    for folder in ('Settings', 'Localization/English', 'AI'):
        paths.update(p for p in (game / folder).rglob('*') if p.is_file())
    for level in maps:
        base = game / 'Levels' / level
        paths.update([base / 'server.zip', base / 'client.zip'])
        paths.update(p for p in (base / 'Info').glob('*') if p.is_file())
    identity = hashlib.sha256(os.path.normcase(str(game)).encode('utf-8'))
    for path in sorted(paths):
        info = path.stat()
        identity.update(json.dumps([path.relative_to(game).as_posix(), info.st_size,
                                    info.st_mtime_ns]).encode('utf-8'))
    return identity.hexdigest()


def default_cache():
    return Path(os.environ.get('LOCALAPPDATA') or Path.home()) / 'BF2 VR Launcher' / 'Standalone'


def build_info():
    spec = read_json(HERE / 'quest-build.json')
    apk = HERE / APK
    if not apk.is_file() or apk.stat().st_size != spec['bytes']:
        raise ValueError('The standalone APK is missing or incomplete. Restore the launcher package.')
    return spec


def cache_record(cache, game, build):
    identity = hashlib.sha256(os.path.normcase(str(game)).encode('utf-8')).hexdigest()
    return cache / identity / build['bundleId'] / 'source.json'


def manifest_ok(directory, levels):
    manifest = read_json(directory / 'manifest.json')
    return (manifest.get('privateOwnerAssets') is True
            and manifest.get('mapCoverage') == list(levels)
            and set(manifest.get('files', {})) == runtime_assets(levels)
            and all((directory / name).is_file() and (directory / name).stat().st_size == info['bytes']
                    for name, info in manifest['files'].items()))


def cached_payload(record, stamp, levels):
    try:
        info = read_json(record)
        directory = Path(info['directory'])
        if (info['sourceStamp'] == stamp
                and digest(directory / 'manifest.json') == info['manifestSha256']
                and manifest_ok(directory, levels)):
            return directory
    except (OSError, ValueError, KeyError, TypeError):
        pass
    return None


def register(record, directory, stamp):
    write_json(record, {'directory': str(directory.resolve()), 'sourceStamp': stamp,
                        'manifestSha256': digest(directory / 'manifest.json')})


def usb_device():
    def usb_serial():
        with adb.connect() as sock:
            adb.request(sock, 'host-usb:get-serialno')
            return adb.read(sock, int(adb.read(sock, 4), 16)).decode().strip()
    try:
        serial = usb_serial()
    except ConnectionRefusedError:
        candidates = [shutil.which('adb'), Path(os.environ.get('APPDATA', '')) / 'SideQuest/platform-tools/adb.exe']
        for name in ('ANDROID_HOME', 'ANDROID_SDK_ROOT'):
            if os.environ.get(name):
                candidates.append(Path(os.environ[name]) / 'platform-tools/adb.exe')
        candidates.append(Path(os.environ.get('LOCALAPPDATA', '')) / 'Android/Sdk/platform-tools/adb.exe')
        executable = next((p for p in candidates if p and Path(p).is_file()), None)
        if not executable:
            raise RuntimeError('Open SideQuest or install Android platform-tools, then connect the headset by USB.') from None
        subprocess.run([str(executable), 'start-server'], check=True, timeout=25)
        serial = usb_serial()
    for line in adb.devices().splitlines():
        fields = line.split()
        if len(fields) >= 2 and fields[:2] == [serial, 'device']:
            model = next((s.removeprefix('model:') for s in fields if s.startswith('model:')), '')
            if model.casefold().removeprefix('meta_') in ('quest_2', 'quest_pro', 'quest_3', 'quest_3s'):
                return serial, model.replace('_', ' ')
    raise RuntimeError('Connect one Meta Quest headset by USB, enable developer mode and allow USB debugging.')


@contextmanager
def install_lock(cache):
    import msvcrt
    cache.mkdir(parents=True, exist_ok=True)
    with (cache / 'installation.lock').open('a+b') as lock:
        if lock.tell() == 0:
            lock.write(b'0')
            lock.flush()
        lock.seek(0)
        try:
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            raise RuntimeError('Another standalone installation is in progress.') from None
        try:
            yield
        finally:
            lock.seek(0)
            msvcrt.locking(lock.fileno(), msvcrt.LK_UNLCK, 1)


def install_prepared(directory, cache, serial):
    import Install
    previous_serial = adb.serial
    try:
        adb.serial = lambda: serial
        Install.install(data_dir=directory, apk=HERE / APK, build_manifest=HERE / 'quest-build.json',
                        result_file=cache / 'last-install.json')
    finally:
        adb.serial = previous_serial


def run(command, game_path, probe=False, *, cache=None, base_only=False):
    cache = default_cache() if cache is None else cache
    game, levels = source(game_path, base_only=base_only)
    build = build_info()
    stamp = source_stamp(game, levels)
    record = cache_record(cache, game, build)
    data = cached_payload(record, stamp, levels)
    summary = 'prepared data available' if data else 'ready to import from your PC'
    print(f'Base BF2: {len(levels)} playable maps; {summary}.', flush=True)
    if command == 'status':
        print('Maps: ' + ', '.join(levels), flush=True)
        if probe:
            print('Authorized USB headset: ' + usb_device()[1], flush=True)
        return
    with install_lock(cache):
        if command == 'install':
            serial, model = usb_device()
            print('USB headset: ' + model, flush=True)
        if digest(HERE / APK) != build['sha256']:
            raise ValueError('Standalone APK failed its release checksum. Restore the launcher package.')
        data = cached_payload(record, stamp, levels)
        if data is None:
            data = record.parent / 'data'
            print('Importing original game files. Large maps can take several minutes each.', flush=True)
            subprocess.run([sys.executable, '-u', str(TOOLS / 'prepare_installed.py'), str(game),
                            *(['--base-only'] if base_only else []), '--output', str(data)], check=True)
            if not manifest_ok(data, levels):
                raise ValueError('The data import did not produce the complete original map selection.')
            register(record, data, stamp)
        if command == 'prepare':
            print(f'Prepared {len(levels)} original maps in {data}', flush=True)
            return
        print('Checking original data and installing the standalone build...', flush=True)
        install_prepared(data, cache, serial)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('status', 'prepare', 'install'))
    parser.add_argument('--game', required=True, type=Path)
    parser.add_argument('--probe', action='store_true', help='Include the USB headset in status')
    parser.add_argument('--base-only', action='store_true', help='Exclude Euro Force and Armored Fury booster maps')
    args = parser.parse_args()
    try:
        run(args.command, args.game, args.probe, base_only=args.base_only)
    except (OSError, EOFError, RuntimeError, ValueError, KeyError, subprocess.SubprocessError) as exc:
        print('Standalone setup stopped: ' + str(exc), flush=True)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
