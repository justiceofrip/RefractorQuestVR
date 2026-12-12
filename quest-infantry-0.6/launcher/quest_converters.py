"""Materialize the playtest's exact converter files from pinned upstream wheels."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import tempfile
import urllib.request
import zipfile


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def download(url, checksum, dest):
    request = urllib.request.Request(url, headers={'User-Agent': 'Battlefield2VR-Launcher'})
    with urllib.request.urlopen(request, timeout=45) as response, dest.open('wb') as output:
        shutil.copyfileobj(response, output)
    if digest(dest) != checksum:
        raise ValueError('The converter download was incomplete or changed. Try Install on Quest again.')


def ensure(root):
    spec = json.loads((root / 'converter-files.json').read_text(encoding='utf-8'))
    packages = root / 'Lib' / 'site-packages'
    for wheel in spec:
        files = wheel['files']
        missing = [name for name, checksum in files.items()
                   if not (packages / name).is_file() or digest(packages / name) != checksum]
        if not missing:
            continue
        print(f"Downloading {wheel['name']} for PC map conversion ({wheel['bytes']/1e6:.1f} MB)...", flush=True)
        with tempfile.TemporaryDirectory(prefix='.converter-', dir=root) as temp:
            scratch = Path(temp)
            archive = scratch / 'download.whl'
            try:
                download(wheel['url'], wheel['sha256'], archive)
            except OSError as error:
                raise OSError(f"Could not download {wheel['name']}. Check your internet connection and retry Install on Quest. {error}") from error
            with zipfile.ZipFile(archive) as bundle:
                for name in missing:
                    output = packages / name
                    output.parent.mkdir(parents=True, exist_ok=True)
                    pending = scratch / 'next'
                    with bundle.open(name) as source, pending.open('wb') as target:
                        shutil.copyfileobj(source, target)
                    if digest(pending) != files[name]:
                        raise ValueError(f'Converter file failed verification: {name}')
                    os.replace(pending, output)
