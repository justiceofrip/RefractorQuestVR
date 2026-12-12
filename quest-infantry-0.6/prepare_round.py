"""Prepare original factions, control-point flags, audio and single-player round settings."""
import argparse
import io
import math
import re
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

import numpy as np
from pack_soldier import pack_soldier
from prepare_soldier_audio import prepare as prepare_soldier_audio
from prepare_map_audio import prepare as prepare_map_audio
from runtime_payload import discover_source_levels, EURO_FORCE

ROOT=Path(__file__).resolve().parent

def export_flags(game,source,destination):
    textures=[]
    ids={}
    batches=[]
    with zipfile.ZipFile(game/'Objects_client.zip') as objects, zipfile.ZipFile(game/'Common_client.zip') as common:
        lookup={}
        for archive,prefix in [(common,'common/'),(objects,'objects/')]:
            for name in archive.namelist():
                lookup[(prefix+name).lower().replace(chr(92),'/')]=(archive,name)
        for line in (source/'flag-models.txt').read_text().splitlines():
            model,name=line.split()
            f=io.BytesIO((source/(name+'.raw')).read_bytes())
            nv,ni,nr=struct.unpack('<3I',f.read(12))
            verts=np.frombuffer(f.read(nv*32),dtype='<f4').reshape(nv,8).copy()
            indices=np.frombuffer(f.read(ni*4),dtype='<u4')
            print(name,'bounds',verts[:,:3].min(0),verts[:,:3].max(0))
            for _ in range(nr):
                start,count,size=struct.unpack('<3I',f.read(12))
                path=f.read(size).decode().lower().replace(chr(92),'/').lstrip('/')
                if not count:continue
                if path not in ids:
                    source_tex=lookup.get(path) or lookup.get(path+'.dds')
                    if not source_tex:raise ValueError('Missing original flag texture '+path)
                    archive,key=source_tex
                    dds=archive.read(key)
                    if not dds.startswith(b'DDS '):raise ValueError('Expected native flag DDS: '+key)
                    ids[path]=len(textures);textures.append(dds)
                unique,ix=np.unique(indices[start:start+count],return_inverse=True)
                batches.append((int(model),ids[path],verts[unique],ix.astype('<u4')))
    with destination.open('wb') as f:
        f.write(struct.pack('<4sIIIIffff',b'BFQ1',1,len(textures),len(batches),2,1,0,0,0)+bytes(16))
        for t in textures:f.write(struct.pack('<I',len(t))+t)
        for model,t,v,i in batches:
            f.write(struct.pack('<4I',model,t,len(v),len(i))+v.tobytes()+i.tobytes())

def prepare_roster(game, destination):
    sources = ["python/game/scoringCommon.py", "python/game/gamemodes/gpm_cq.py"]
    wanted = {"SCORE_KILL", "SCORE_REVIVE", "SCORE_TEAMKILL", "SCORE_SUICIDE",
              "SCORE_CAPTURE", "SCORE_NEUTRALIZE", "SCORE_CAPTUREASSIST",
              "SCORE_NEUTRALIZEASSIST", "SCORE_DEFEND", "SCORE_KILLASSIST_DAMAGE",
              "HEAL_POINT_LIMIT", "GIVEAMMO_POINT_LIMIT", "REPLENISH_POINT_MIN_INTERVAL"}
    values = {}
    for name in sources:
        text = (game/name).read_text(encoding="latin1")
        for key, value in re.findall(r"^([A-Z_]+)\s*=\s*(-?\d+)\b", text, re.M):
            if key in wanted:
                values[key] = int(value)
    if set(values) != wanted:
        raise ValueError("Missing native scoring values: "+str(wanted-values.keys()))
    names = []
    for line in (game/"AI/BotNames.ai").read_text(encoding="latin1").splitlines():
        key, _, name = line.strip().partition(" ")
        if key.lower()=="aisettings.addbotname" and name.strip() and name.strip() not in names:
            names.append(name.strip())
    if len(names)<15:
        raise ValueError("Insufficient original bot names")
    lines = [f"{k} {v}" for k,v in sorted(values.items())] + ["bot "+name for name in names]
    destination.write_text("\n".join(lines)+"\n",encoding="utf-8")

def prepare_round_settings(game, profile, destination):
    values={}
    keys={'ticketratio':'ticketRatio','spawntime':'spawnTime','mandowntime':'manDownTime'}
    for path in (game/'Settings/ServerSettings.con',profile):
        if path is None:continue
        for line in path.read_text(encoding='latin1').splitlines():
            args=line.split()
            if len(args)!=2:continue
            k=args[0].lower().removeprefix('gameserversettings.set').removeprefix('sv.')
            if k in keys:values[keys[k]]=int(args[1])
    if set(values)!=set(keys.values()):raise ValueError('Incomplete BF2 server settings')
    required = ('radius','headClearance','allowedHeightDiff','maxSlope')
    names = {name.lower():name for name in required}
    nav = {}
    group = ''
    for line in (game/'AI/AIPathfinding.ai').read_text(encoding='latin1').splitlines():
        words = line.split()
        if len(words) != 2:
            continue
        key, value = words
        if key.lower() == 'aipathfinding.createmap':
            group = value.lower()
        if group == 'infantry' and key.lower().startswith('aipathfinding.map.'):
            name = names.get(key.rsplit('.',1)[-1].lower())
            if name is not None:
                nav[name] = value
    if any(name not in nav or not math.isfinite(float(nav[name])) or float(nav[name]) <= 0 for name in required):
        raise ValueError('Incomplete BF2 infantry pathfinding settings')
    destination.write_text(''.join(f'sv.{k} {v}\n' for k,v in values.items())+
                           ''.join(f'nav.{name} {nav[name]}\n' for name in required))


def prepare(game,profile,audio_profile=None,*,out=None,assets=None,checks=None,levels=None):
    levels=discover_source_levels(game) if levels is None else levels
    eu_level=next((folder for folder in levels if folder in EURO_FORCE),None)
    out=out or ROOT/'prepared'
    assets=assets or ROOT/'assets'
    checks=checks or ROOT/'checks'
    out.mkdir(parents=True,exist_ok=True)
    checks.mkdir(parents=True,exist_ok=True)
    prepare_roster(game,out/'infantry-round.con')
    prepare_round_settings(game,profile,out/'round-settings.con')
    with zipfile.ZipFile(game/'Common_server.zip') as common:
        for name in ('materialManagerSettings.con','materialManagerDefine.con'):
            (out/name).write_bytes(common.read('Material/'+name))
    prepare_soldier_audio(game,out/'Soldier_audio.zip')
    if audio_profile is None and profile is not None and profile.with_name('Audio.con').is_file():
        audio_profile=profile.with_name('Audio.con')
    prepare_map_audio(game,out/'Map_audio.zip',audio_profile,levels)
    exporter=ROOT/'host-build'
    for army in ['mec','us','ch']+(['eu'] if eu_level else []):
        source=assets if army=='mec' else assets/army
        subprocess.run([exporter/'soldier_export.exe',game,source,army],check=True)
        pack_soldier(source/'soldier.raw',game,out/(army+'-medic.bqa'))
    if eu_level:
        subprocess.run([exporter/'equipment_export.exe',game,assets/'eu',eu_level],check=True)
        subprocess.run([sys.executable,ROOT/'prepare_equipment.py','--mod',game,'--army','eu',
                        '--assets',assets/'eu','--output',out,'--checks',checks],check=True)
    subprocess.run([exporter/'equipment_export.exe',game,assets/'flags','flags' if eu_level else 'base-flags'],check=True)
    export_flags(game,assets/'flags',out/'karkand-flags.bfq')

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('game',type=Path)
    parser.add_argument('--profile',type=Path)
    parser.add_argument('--audio-profile',type=Path)
    args=parser.parse_args()
    prepare(args.game,args.profile,args.audio_profile)
