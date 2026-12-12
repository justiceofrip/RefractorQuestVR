"""Copy original menu metadata from the owner's BF2, not recreated UI artwork."""
from pathlib import Path
import json,zipfile,hashlib,argparse,re
from runtime_payload import discover_source_levels
ROOT=Path(__file__).resolve().parent
parser=argparse.ArgumentParser()
parser.add_argument("--game",type=Path,default=Path("C:/BF2 VR PROJECT/Battlefield 2"))
parser.add_argument("--video-profile",type=Path)
parser.add_argument('--output',type=Path,default=ROOT/'prepared')
parser.add_argument('--checks',type=Path,default=ROOT/'checks')
parser.add_argument('--base-only',action='store_true')
args=parser.parse_args()
MOD=args.game/"mods/bf2" if (args.game/"mods/bf2").is_dir() else args.game
out=args.output/'OriginalMenu.zip'
entries={}
level_info=[f'Levels/{folder}/Info/*' for folder in discover_source_levels(MOD, base_only=args.base_only)]
for pattern in ['mod.desc','Localization/English/*','Settings/*',*level_info]:
    for p in MOD.glob(pattern):
        if p.is_file():entries[p.relative_to(MOD).as_posix()]=p.read_bytes()
if args.video_profile:
    quality=("TerrainQuality","GeometryQuality","LightingQuality","DynamicLightingQuality","DynamicShadowsQuality","EffectsQuality","TextureQuality","TextureFilteringQuality","Antialiasing","ViewDistanceScale","VideoOptionScheme")
    # Import render preferences only; screen resolution comes from the XR runtime.
    values={}
    for line in args.video_profile.read_text(encoding="utf-8-sig").splitlines():
        parts=line.split()
        if len(parts)==2 and parts[0].startswith("VideoSettings.set") and parts[0][17:] in quality and re.fullmatch(r"Off|[0-9]+(?:Samples|(?:\.[0-9]+)?)",parts[1]):
            values[parts[0]]=parts[1]
    if len(values)!=len(quality):raise ValueError("Incomplete or unsupported original video profile")
    entries["Settings/QuestVideoDefaults.con"]="".join(k+" "+v+"\n" for k,v in values.items()).encode("ascii")
with zipfile.ZipFile(out,'w',zipfile.ZIP_DEFLATED,compresslevel=3) as z:
    for name,data in sorted(entries.items()):z.writestr('mods/bf2/'+name,data)
    z.writestr('mods/bf2/.menu-import-paths','\n'.join('mods/bf2/'+n for n in sorted(entries)))
(args.checks/'original-menu-assets.json').write_text(json.dumps({'source':str(MOD),'archive':out.name,'sha256':hashlib.sha256(out.read_bytes()).hexdigest(),'files':{n:hashlib.sha256(d).hexdigest() for n,d in entries.items()}},indent=2))
print(f'Original BF2 menu metadata: {len(entries)} files; {out.stat().st_size} bytes')
