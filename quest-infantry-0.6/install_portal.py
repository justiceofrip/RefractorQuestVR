"""Install the unified Refractor VR Portal APK + verified BF2 & BF2142 standalone payloads onto Meta Quest."""
from __future__ import annotations

import argparse
import hashlib
import json
import shlex
import struct
import sys
from pathlib import Path

import adb_bridge as adb
import Install as bf2_install

ROOT = Path(__file__).resolve().parent
PKG = bf2_install.PKG
q = shlex.quote


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(1 << 20):
            h.update(chunk)
    return h.hexdigest()


def push_private_relpath(source: Path, rel_posix: str, expected_sha: str) -> None:
    if ".." in Path(rel_posix).parts or rel_posix.startswith("/"):
        raise RuntimeError(f"Refusing unsafe relative destination: {rel_posix}")
    remote = f"files/{rel_posix}"
    remote_dir = str(Path(remote).parent).replace("\\", "/")
    adb.shell(f"run-as {PKG} mkdir -p {q(remote_dir)}")

    def remote_hash(path: str) -> str | None:
        parts = adb.shell(f"run-as {PKG} sha256sum {q(path)}").split()
        return parts[0] if parts else None

    if remote_hash(remote) == expected_sha:
        return

    print(f"Transferring {rel_posix} ...", flush=True)
    pending = f"{remote}.pending"
    cmd = f"run-as {PKG} sh -c {q('cat > ' + pending)}"
    with adb.transport() as sock:
        adb.request(sock, "shell,v2,raw:" + cmd)
        with source.open("rb") as f:
            while block := f.read(65536):
                sock.sendall(struct.pack("<BI", 0, len(block)) + block)
        sock.sendall(struct.pack("<BI", 4, 0))
        messages = []
        while True:
            kind, size = struct.unpack("<BI", adb.read(sock, 5))
            data = adb.read(sock, size)
            if kind == 3:
                if not data or data[0] != 0:
                    raise RuntimeError("Transfer failed: " + b"".join(messages).decode(errors="replace"))
                break
            if kind in (1, 2):
                messages.append(data)

    if remote_hash(pending) != expected_sha:
        raise RuntimeError(f"Checksum mismatch after transfer: {rel_posix}")
    moved = adb.shell(f"run-as {PKG} mv {q(pending)} {q(remote)}; echo MOVE_EXIT:$?")
    if "MOVE_EXIT:0" not in moved or remote_hash(remote) != expected_sha:
        raise RuntimeError(f"Failed finalizing transfer: {rel_posix}")


def install_portal(portal_dir: Path, apk: Path | None, build_manifest: Path | None, skip_apk: bool) -> None:
    manifest_path = portal_dir / "portal-manifest.json"
    if not manifest_path.is_file():
        raise RuntimeError(f"Missing {manifest_path}. Run prepare_portal.py first.")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("privateOwnerAssets") is not True:
        raise RuntimeError("Invalid portal manifest.")

    games = manifest.get("games", {})
    bf2_info = games.get("bf2", {})
    bf2_dir = Path(bf2_info["preparedDir"]) if "preparedDir" in bf2_info else None

    if bf2_dir and (bf2_dir / "manifest.json").is_file() and not skip_apk:
        bf2_install.install(data_dir=bf2_dir, apk=apk, build_manifest=build_manifest)
    elif not skip_apk:
        default_dir = ROOT / "dist" if (ROOT / "dist" / "BF2-Quest-Standalone-0.7.apk").is_file() else ROOT
        apk_path = apk or (default_dir / "BF2-Quest-Standalone-0.7.apk")
        if not apk_path.is_file():
            raise RuntimeError(f"APK not found at {apk_path}. Build with build_android.py or pass --skip-apk.")
        temp = "/data/local/tmp/refractor-portal-install.apk"
        adb.push(apk_path, temp)
        try:
            res = adb.shell("pm install -r " + q(temp))
            print(res, flush=True)
            if "Success" not in res:
                raise RuntimeError("APK installation failed")
        finally:
            adb.shell("rm -f " + q(temp))

    bf2142_info = games.get("bf2142", {})
    files = bf2142_info.get("files", {})
    for rel, meta in files.items():
        src = portal_dir / rel
        if not src.is_file() or sha256_file(src) != meta["sha256"]:
            raise RuntimeError(f"Local BF2142 asset failed SHA-256 verification: {rel}")
        push_private_relpath(src, rel, meta["sha256"])

    print(
        f"Refractor VR Portal ready on Quest! BF2142 maps synced: {len(bf2142_info.get('maps', []))}, "
        f"Walker Hangar: {'yes' if bf2142_info.get('walkersPack') else 'no'}",
        flush=True,
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--portal-dir", type=Path, default=ROOT / "prepared-portal")
    parser.add_argument("--apk", type=Path, help="Path to signed Refractor VR Portal APK")
    parser.add_argument("--build-manifest", type=Path, help="Path to build-manifest.json")
    parser.add_argument("--skip-apk", action="store_true", help="Sync prepared BF2142/Portal data only")
    args = parser.parse_args()
    try:
        install_portal(args.portal_dir.resolve(), args.apk, args.build_manifest, args.skip_apk)
        return 0
    except Exception as exc:
        print("PORTAL INSTALL STOPPED:", exc, file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
