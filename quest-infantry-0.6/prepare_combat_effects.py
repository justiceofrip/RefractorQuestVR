"""Transfer original tracer, muzzle flash, and vehicle countermeasure artwork and effects."""
import argparse
import re
from pathlib import Path
from zipfile import ZipFile


def prepare(game, output):
    sprite_textures = set()
    with ZipFile(game / "Objects_server.zip") as templates:
        # Stock PIFlareFire projectiles attach these two native effect bundles.
        # Keep their original definitions beside the artwork used by their supported sprite layers.
        bundle_scripts = []
        for path in templates.namelist():
            parts = path.lower().split("/")
            if len(parts) < 3:
                continue
            countermeasure = parts[-2] in {"e_flare_decoy", "e_smokegrenade"}
            boost = parts[-2] == "e_jetexhaust" and Path(parts[-1]).stem in {"e_jetexhaust_ab", "e_jetexhaust_ab_s"}
            if not (countermeasure or boost):
                continue
            if not path.lower().endswith((".con", ".tweak")):
                continue
            script = templates.read(path)
            bundle_scripts.append((templates.getinfo(path), script))
            if path.lower().endswith(".tweak"):
                for block in re.split(r"(?im)^ObjectTemplate\.create[ \t]+", script.decode("latin1"))[1:]:
                    if not block.lower().startswith("spriteparticlesystem ") or not re.search(
                            r"(?im)^ObjectTemplate\.emitterType[ \t]+(?:Standard|RadialDirection|Radial)\s*$", block):
                        continue
                    texture = re.search(r"(?im)^ObjectTemplate\.textureName[ \t]+(\S+)", block)
                    if texture:
                        relative = texture[1].replace("\\", "/").lower().removeprefix("objects/")
                        sprite_textures.add(relative if relative.endswith(".dds") else relative + ".dds")
        for name in templates.namelist():
            if "/muzzleflashes/" not in name.lower() or not name.lower().endswith(".tweak"):
                continue
            for block in re.split(r"(?im)^ObjectTemplate\.create[ \t]+", templates.read(name).decode("latin1"))[1:]:
                if not block.lower().startswith("spriteparticlesystem ") or not re.search(
                        r"(?im)^ObjectTemplate\.showInFirstPerson[ \t]+1\s*$", block):
                    continue
                texture = re.search(r"(?im)^ObjectTemplate\.textureName[ \t]+(\S+)", block)
                if texture:
                    path = texture[1].replace("\\", "/").lower().removeprefix("objects/")
                    sprite_textures.add(path if path.endswith(".dds") else path+".dds")
    with ZipFile(game / "Objects_client.zip") as original, ZipFile(output, "w") as target:
        missing=sprite_textures-{name.lower() for name in original.namelist()}
        if missing:
            raise ValueError(f"Missing original sprite artwork: {sorted(missing)}")
        for info, script in bundle_scripts:
            target.writestr(info, script)
        for name in sorted(original.namelist()):
            path = name.lower()
            tracer=path.startswith("effects/weapons/tracers/geometry/") and path.endswith((".bundledmesh", ".dds"))
            flash=path.startswith("effects/weapons/muzzleflashes/geometry/") and path.endswith((".bundledmesh",".dds"))
            if tracer or flash or path in sprite_textures:
                target.writestr(original.getinfo(name), original.read(name))
    print(f"Prepared {output.name} from {game / 'Objects_client.zip'}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="Original mods/bf2 directory")
    args = parser.parse_args()
    prepare(args.game, Path(__file__).resolve().parent / "prepared/CombatGraphics.zip")
