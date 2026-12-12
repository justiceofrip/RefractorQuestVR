"""Unified Refractor VR Portal asset importer for Battlefield 2 + Battlefield 2142 (owner-local only)."""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(1 << 20):
            h.update(chunk)
    return h.hexdigest()


def resolve_bf2(path: Path | None) -> Path | None:
    if path is None:
        return None
    p = path.expanduser().resolve()
    if (p / "mods" / "bf2").is_dir():
        p = p / "mods" / "bf2"
    return p if (p / "Objects_server.zip").is_file() else None


def resolve_bf2142(path: Path | None) -> Path | None:
    if path is None:
        return None
    p = path.expanduser().resolve()
    for candidate in (
        p / "mods" / "bf2142",
        p / "Battlefield 2142 Deluxe" / "mods" / "bf2142",
        p,
    ):
        if (candidate / "Objects" / "Vehicles_server.zip").is_file() or (candidate / "Sound_client.zip").is_file():
            return candidate
    return None


def scan_levels(mod_dir: Path) -> list[dict]:
    levels_dir = mod_dir / "Levels"
    if not levels_dir.is_dir():
        return []
    found = []
    for entry in sorted(levels_dir.iterdir(), key=lambda x: x.name.lower()):
        if not entry.is_dir():
            continue
        if not ((entry / "server.zip").is_file() and (entry / "client.zip").is_file()):
            continue
        modes: list[tuple[str, int]] = []
        display = entry.name.replace("_", " ")
        info_dir = entry / "Info"
        if info_dir.is_dir():
            for desc in info_dir.glob("*.desc"):
                try:
                    root = ET.fromstring(desc.read_text(encoding="utf-8", errors="ignore"))
                    name_el = root.find("name")
                    if name_el is not None and name_el.text and name_el.text.strip():
                        display = name_el.text.strip()
                    for mode_el in root.findall(".//mode"):
                        mtype = mode_el.attrib.get("type", "")
                        for mt in mode_el.findall("maptype"):
                            players = int(mt.attrib.get("players", "0") or 0)
                            if mtype and players > 0:
                                modes.append((mtype, players))
                except Exception:
                    pass
                break
        found.append({
            "folder": entry.name,
            "name": display,
            "modes": modes,
            "singleplayer": any(m in {"sp1", "sp2", "sp3", "gpm_sp", "gpm_coop"} for m, _ in modes),
            "titan": any(m == "gpm_ti" for m, _ in modes),
        })
    return found


def prepare_bf2142(mod_dir: Path, out_dir: Path, levels: list[str] | None, walkers_only: bool) -> dict:
    exporter = ROOT / "host-build" / "bf2142_export.exe"
    if not exporter.is_file():
        raise FileNotFoundError(
            f"Missing {exporter}. Run Build-Host.ps1 first to compile the C++ exporters."
        )
    target = out_dir / "bf2142"
    target.mkdir(parents=True, exist_ok=True)
    cmd = [str(exporter), str(mod_dir), str(target)]
    if walkers_only:
        cmd.append("--walkers-only")
    elif levels:
        for lvl in levels:
            cmd.extend(["--level", lvl])
    subprocess.run(cmd, check=True)

    exported_files = {}
    exported_maps = []
    for p in sorted(target.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(out_dir).as_posix()
        exported_files[rel] = {"bytes": p.stat().st_size, "sha256": sha256_file(p)}
        if p.parent.name == "maps" and p.suffix == ".json":
            exported_maps.append(p.stem)
    return {
        "sourceMod": str(mod_dir),
        "walkersPack": (target / "portal-walkers.bfls").is_file(),
        "maps": exported_maps,
        "files": exported_files,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bf2", type=Path, help="Battlefield 2 install root or mods/bf2")
    parser.add_argument("--bf2142", type=Path, help="Battlefield 2142 install root or mods/bf2142")
    parser.add_argument("--bf2142-level", action="append", default=[], help="Specific BF2142 map(s) to export")
    parser.add_argument("--walkers-only", action="store_true", help="Only export BF2142 Portal walker hangar meshes")
    parser.add_argument("--prepare-bf2", action="store_true", help="Also run full BF2 prepare_installed.py import")
    parser.add_argument("--base-only", action="store_true", help="BF2 base maps only (skip Euro Force / Armored Fury)")
    parser.add_argument("--output", type=Path, default=ROOT / "prepared-portal", help="Unified portal payload directory")
    parser.add_argument("--status", action="store_true", help="Inspect installations and print map counts without exporting")
    args = parser.parse_args()

    bf2_mod = resolve_bf2(args.bf2)
    bf2142_mod = resolve_bf2142(args.bf2142)

    if args.status:
        if bf2_mod:
            bf2_maps = scan_levels(bf2_mod)
            sp = sum(1 for m in bf2_maps if m["singleplayer"])
            print(f"BF2:    {bf2_mod} -> {len(bf2_maps)} maps ({sp} SP)")
        elif args.bf2:
            print(f"BF2:    NOT FOUND at {args.bf2}")
        if bf2142_mod:
            m2142 = scan_levels(bf2142_mod)
            sp = sum(1 for m in m2142 if m["singleplayer"])
            ti = sum(1 for m in m2142 if m["titan"])
            print(f"BF2142: {bf2142_mod} -> {len(m2142)} maps ({sp} SP, {ti} Titan)")
        elif args.bf2142:
            print(f"BF2142: NOT FOUND at {args.bf2142}")
        return 0

    if not bf2_mod and not bf2142_mod:
        raise SystemExit("Provide --bf2 and/or --bf2142 pointing to your local game installation(s).")

    out_dir = args.output.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    manifest: dict = {
        "schema": "refractor-portal-v1",
        "privateOwnerAssets": True,
        "games": {},
    }

    if bf2_mod:
        if args.prepare_bf2:
            bf2_out = out_dir / "bf2"
            cmd = [sys.executable, str(ROOT / "prepare_installed.py"), str(bf2_mod), "--output", str(bf2_out)]
            if args.base_only:
                cmd.append("--base-only")
            subprocess.run(cmd, check=True)
            manifest["games"]["bf2"] = {"preparedDir": str(bf2_out), "sourceMod": str(bf2_mod)}
        else:
            bf2_maps = scan_levels(bf2_mod)
            manifest["games"]["bf2"] = {
                "sourceMod": str(bf2_mod),
                "discoveredMaps": [m["folder"] for m in bf2_maps],
                "note": "Pass --prepare-bf2 to run the full BF2 scene/audio asset packager.",
            }

    if bf2142_mod:
        manifest["games"]["bf2142"] = prepare_bf2142(
            bf2142_mod, out_dir, args.bf2142_level or None, args.walkers_only
        )

    manifest_path = out_dir / "portal-manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"Wrote unified portal manifest: {manifest_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
