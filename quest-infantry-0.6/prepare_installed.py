"""Prepare supported single-player maps and shared assets from an installed PC copy of BF2."""
import argparse
import json
import stat
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from prepare_assets import prepare_shared
from prepare_combat_effects import prepare as prepare_effects
from prepare_round import prepare as prepare_round
from runtime_payload import LEVELS, discover_source_levels, runtime_assets

ROOT=Path(__file__).resolve().parent

def publish(data, destination, previous):
    # The previous import stays intact during source reading, conversion and hashing.
    if destination.is_symlink() or (destination.exists() and getattr(destination.stat(follow_symlinks=False),'st_file_attributes',0) & stat.FILE_ATTRIBUTE_REPARSE_POINT):
        raise ValueError(f'Choose an output directory instead of a filesystem link: {destination}')
    if destination.exists():
        known=runtime_assets(LEVELS)|{'manifest.json'}
        if (not destination.is_dir()
                or any(not path.is_file() or path.is_symlink() or path.name not in known for path in destination.iterdir())):
            raise ValueError(f'Output contains files outside the prepared BF2 payload: {destination}')
        if any(destination.iterdir()):
            manifest=destination/'manifest.json'
            if not manifest.is_file() or json.loads(manifest.read_text()).get('privateOwnerAssets') is not True:
                raise ValueError(f'Existing output is not a previous BF2 import: {destination}')
        destination.rename(previous)
    try:
        data.rename(destination)
    except OSError:
        if previous.exists():
            previous.rename(destination)
        raise

def prepare(game, destination, profile=None, audio_profile=None, video_profile=None, *, base_only=False):
    game=game.resolve(strict=True)
    if (game/'mods/bf2').is_dir():
        game=game/'mods/bf2'
    if game.name.casefold()!='bf2':
        raise ValueError(f'Select the original Battlefield 2 game or its mods/bf2 folder: {game}')
    levels=discover_source_levels(game,base_only=base_only)
    if not levels:
        raise ValueError(f'No supported single-player maps are installed in {game/"Levels"}')
    destination=destination.absolute()
    resolved_destination=destination.resolve()
    if game==resolved_destination or game in resolved_destination.parents or resolved_destination in game.parents:
        raise ValueError('Choose an output outside the original game folder.')
    destination.parent.mkdir(parents=True,exist_ok=True)
    print('Preparing '+', '.join(levels),flush=True)
    def script(name,*args):
        subprocess.run([sys.executable,ROOT/name,*args],check=True)
    with TemporaryDirectory(prefix='.bf2-prepare-',dir=destination.parent) as temporary:
        work=Path(temporary)
        data,assets,checks=work/'data',work/'assets',work/'checks'
        checks.mkdir()
        prepare_shared(game,data,levels)
        prepare_round(game,profile,audio_profile,out=data,assets=assets,checks=checks,levels=levels)
        subprocess.run([ROOT/'host-build/equipment_export.exe',game,assets],check=True)
        script('prepare_equipment.py','--mod',game,'--assets',assets,'--output',data,'--checks',checks)
        prepare_effects(game,data/'CombatGraphics.zip')
        script('prepare_menu.py','--game',game,'--output',data,'--checks',checks,
               *(['--base-only'] if base_only else []),
               *(['--video-profile',video_profile] if video_profile else []))
        script('prepare_menu_movies.py','--game',game,'--output',data,'--checks',checks)
        for level in levels:
            script('prepare_scene.py','--game',game,'--level',level,'--output',data,'--checks',checks)
        from update_manifest import update
        update(levels,folder=data)
        publish(data,destination,work/'previous')
    return levels

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game',type=Path,help='Battlefield 2 installation or mods/bf2')
    parser.add_argument('--output',type=Path,default=ROOT/'prepared')
    parser.add_argument('--profile',type=Path,help='Original single-player server settings')
    parser.add_argument('--audio-profile',type=Path)
    parser.add_argument('--video-profile',type=Path)
    parser.add_argument('--base-only',action='store_true',help='Prepare BF2 and its free map updates only')
    args=parser.parse_args()
    prepare(args.game,args.output,args.profile,args.audio_profile,args.video_profile,base_only=args.base_only)
