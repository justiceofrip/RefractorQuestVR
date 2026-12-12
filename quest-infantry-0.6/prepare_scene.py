"""Import a BF2 level from its original archives, including lighting, LODs and DDS mips."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import struct
import shutil
import zipfile
from prepare_undergrowth import append_growth
from runtime_payload import LEVELS

ROOT = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--game", type=Path, required=True)
parser.add_argument("--output", type=Path, default=ROOT / "prepared")
parser.add_argument("--level", default="Strike_at_Karkand")
parser.add_argument("--checks", type=Path, default=ROOT/"checks")
args = parser.parse_args()
args.checks.mkdir(parents=True,exist_ok=True)
game = args.game.resolve()
if (game / "mods/bf2").is_dir():
    game = game / "mods/bf2"
folders = {p.name.casefold(): p for p in (game / "Levels").iterdir() if p.is_dir()}
directory = folders.get(args.level.casefold())
if directory is None:
    parser.error(f"No installed level named {args.level!r}")
level = directory.name
# Preserve the render origins used for matched captures in the existing two levels.
stem, archive_name = next((entry for folder, entry in LEVELS.items() if folder.casefold() == level.casefold()),
                          (level.lower(), level))
anchor = {"karkand": "-205,-22", "sharqi": "-154,-129"}.get(stem, "0,0")

class LevelZip(zipfile.ZipFile):
    """Match the PC filesystem's case-insensitive resource lookup."""
    def __init__(self, path):
        super().__init__(path)
        self.paths = {name.lower(): name for name in self.namelist()}

    def read(self, name):
        return super().read(self.paths[name.lower()])

with LevelZip(directory / "server.zip") as source:
    config = source.read("Init.con").decode("latin1")
distance = re.search(r"(?im)^GameLogic\.MaximumLevelViewDistance\s+([\d.]+)", config)
if not distance:
    raise ValueError("Original level view distance is missing")
out = args.output.resolve()
out.mkdir(parents=True, exist_ok=True)
scene = out / (stem+".bfq")
coverage = out / (stem+"-visible-templates.txt")
def pending(path):
    return path.with_suffix(path.suffix + ".pending")
result = subprocess.run([ROOT / "host-build/map_export.exe", game, level, pending(scene), pending(coverage),
                         args.checks / (stem+"-textures.txt"), anchor, distance[1]], capture_output=True, text=True)
print(result.stdout, end="", flush=True)
(args.checks / (stem+"-import.log")).write_text(result.stdout + result.stderr, encoding="utf-8")
if result.returncode:
    raise RuntimeError(result.stderr)
# The map carries the owner's complete water textures with their original mip chains.
# DXT cube faces are stored +X, -X, +Y, -Y, +Z, -Z in the level archive.
with LevelZip(directory / "server.zip") as server:
    water = server.read("Water.con").decode("latin1")
def water_values(key, count):
    match = re.search(r"(?im)^renderer\." + key + r"\s+([-+.0-9/]+)", water)
    values = list(map(float, match[1].split("/"))) if match else []
    if len(values) != count:
        raise ValueError("Missing original water parameter " + key)
    return values
with (LevelZip(directory / "client.zip") as client,
      LevelZip(game / "Common_client.zip") as common,
      pending(scene).open("r+b") as stream):
    magic, version = struct.unpack("<4sI", stream.read(8))
    if magic != b"BFQ1" or version not in (7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17):
        raise ValueError("Rebuild map_export before importing the driver cockpit models")
    stream.seek(0, os.SEEK_END)
    values = water_values("waterAnimSpeed", 1) + water_values("waterSpecularPower", 1) + water_values("waterSpecularColor", 4)
    stream.write(struct.pack("<6f", *values))
    frames = [client.read("Water/EnvMap.dds")] + [common.read(f"Textures/waterbump/Waterbump_{i:02}.dds") for i in range(1, 9)]
    for data in frames:
        stream.write(struct.pack("<I", len(data)))
        stream.write(data)
    append_growth(stream, client)
os.replace(pending(scene), scene)
os.replace(pending(coverage), coverage)
for kind in ("client", "server"):
    source = directory / (kind+".zip")
    target = out / (archive_name+"_"+kind+".zip")
    shutil.copyfile(source,pending(target))
    os.replace(pending(target),target)
