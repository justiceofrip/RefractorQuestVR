"""Copy the native menu sounds and selected maps' ambient recordings from the owner's installation."""
import argparse
import re
import shlex
from xml.etree import ElementTree
from pathlib import Path
from zipfile import ZipFile, ZIP_STORED

from runtime_payload import discover_source_levels

def profile_volume(profile, key, fallback):
    if profile is None or not profile.is_file():
        return fallback
    values = re.findall(rf'(?im)^AudioSettings\.set{key}Volume\s+(\S+)', profile.read_text())
    value = float(values[-1]) if values else fallback
    if not 0 <= value <= 1:
        raise ValueError(f"Invalid {key} volume in {profile}")
    return value

def prepare(game, destination, audio_profile=None,levels=None):
    levels=discover_source_levels(game) if levels is None else levels
    if audio_profile is not None:
        audio_profile = audio_profile.resolve(strict=True)
    temp = destination.with_suffix('.building')
    wanted = set()
    with ZipFile(game/'Menu_client.zip') as menu:
        for line in menu.read('MenuSounds.con').decode('latin1').splitlines():
            command = line.split(maxsplit=1)
            if command and command[0].lower()=='sound.addmenusound':
                words = shlex.split(line)
                wanted.update(p.lower() for p in words[2].split(','))
    scores = {}
    def add_music(name, descriptor):
        path = (ElementTree.parse(descriptor).getroot().findtext('music') or '').strip().replace('\\','/').lower()
        if path:
            wanted.add(path)
            scores[name] = path
    add_music('frontend', game/'Mod.desc')
    for folder in levels:
        add_music(folder.lower(), game/'Levels'/folder/'Info'/(folder+'.desc'))
        with ZipFile(game/'Levels'/folder/'server.zip') as source:
            names = {n.lower(): n for n in source.namelist()}
            if 'ambientobjects.con' not in names:
                continue
            script = source.read(names['ambientobjects.con']).decode('latin1')
            for match in re.finditer(r'(?im)^\s*ObjectTemplate\.soundFilename\s+"?([^"\s]+\.ogg)', script):
                path = match[1].replace('\\', '/').lower()
                if path.startswith('common/'):
                    wanted.add(path)
                # Level-local recordings already travel in the original client.zip.
    with ZipFile(game/'Common_client.zip') as assets, ZipFile(temp, 'w', ZIP_STORED) as out:
        paths = {('common/'+n).lower(): n for n in assets.namelist()}
        # The original material table selects the ground-contact sound from the
        # WheelEffectBundle's effect material paired with the struck surface.
        material_script = assets.read(paths['common/material/materialmanagersettings.con']).decode('latin1')
        ground_roles = {name.lower() for name in re.findall(
            r'(?im)^MaterialManager\.setSoundTemplate[ \t]+0[ \t]+(S_GroundContact_\S+)', material_script)}
        impact_script = assets.read(paths['common/material/impactsounds.con']).decode('latin1')
        wanted.add("common/sound/audiotweak.con")
        for block in re.split(r'(?im)(?=^ObjectTemplate\.(?:create|activeSafe) )',impact_script):
            role=re.match(r'(?i)^ObjectTemplate\.(?:create|activeSafe) Sound (\S+)',block)
            if role and role[1].lower() in ground_roles:
                recording=re.search(r'(?im)^ObjectTemplate\.soundFilename[ \t]+"([^"]+)"',block)
                if recording:
                    wanted.update(p.lower() for p in recording[1].split(','))
        # Occupied PlayerControlObject ambient slots use their own original stereo/mono takes.
        cockpit=set()
        server_archives=[p for p in (game/'Objects_server.zip', game/'Booster_server.zip') if p.is_file()]
        for server_zip in server_archives:
            with ZipFile(server_zip) as scripts:
                for name in scripts.namelist():
                    if name.lower().startswith('effects/ambient/staticfx/') and name.lower().endswith('.tweak'):
                        script = scripts.read(name).decode('latin1')
                        for block in re.split(r'(?im)(?=^ObjectTemplate\.(?:create|activeSafe) )', script):
                            if not re.match(r'(?i)^ObjectTemplate\.(?:activeSafe|create) Sound \S+_Start\s', block):
                                continue
                            if re.search(r'(?im)^ObjectTemplate\.(?:pitchEnvelope|volumeEnvelope)\s', block):
                                continue
                            if re.search(r'(?im)^ObjectTemplate\.loopCount[ \t]+0\s*$', block) and re.search(
                                r'(?im)^ObjectTemplate\.is3dSound[ \t]+1\s*$', block):
                                recording = re.search(r'(?im)^ObjectTemplate\.soundFilename[ \t]+"([^",]+\.wav)"', block)
                                if recording:
                                    cockpit.add(recording[1].replace('\\', '/').lower())
                        continue
                    if not (name.lower().startswith('vehicles/') and name.lower().endswith('.tweak')):
                        continue
                    text=scripts.read(name).decode('latin1')
                    seats={('s_'+seat+'_ambient').lower() for seat in re.findall(
                        r'(?im)^ObjectTemplate\.(?:activeSafe|create)[ \t]+PlayerControlObject[ \t]+(\S+)',text)}
                    blocks=re.split(r'(?im)(?=^ObjectTemplate\.(?:activeSafe|create) )', text)
                    helicopter_vehicle=re.search(r'(?im)^ObjectTemplate\.vehicleCategory[ \t]+VCHelicopter\s*$',text)
                    engine_sounds=set()
                    horn_sounds=set()
                    for block in blocks:
                        if re.match(r'(?i)^ObjectTemplate\.(?:activeSafe|create) Engine ',block):
                            helicopter=re.search(r'(?im)^ObjectTemplate\.setEngineType[ \t]+c_ETHelicopter\s*$',block)
                            new_car=(re.search(r'(?im)^ObjectTemplate\.setEngineType[ \t]+c_ETNewCar2\s*$',block)
                                     and re.search(r'(?im)^ObjectTemplate\.audio\.newStyleAudio[ \t]+1\s*$',block))
                            fixed_wing=re.search(r'(?im)^ObjectTemplate\.setEngineType[ \t]+c_ETPlane\s*$',block)
                            if (helicopter_vehicle and helicopter) or fixed_wing or new_car:
                                engine_sounds.update(s.lower() for s in re.findall(
                                    r'(?im)^ObjectTemplate\.addTemplate[ \t]+(S_[^\s]+_(?:Idle|Rpm1|Rpm2|Load))\s*$', block))
                        if re.match(r'(?i)^ObjectTemplate\.(?:activeSafe|create) GenericFireArm Car_horn\s',block):
                            horn_sounds.update(s.lower() for s in re.findall(
                                r'(?im)^ObjectTemplate\.addTemplate[ \t]+(S_Car_horn_Fire(?:1P(?:_Outdoor)?|3P))\s*$',block))
                    for block in blocks:
                        sound=re.match(r'(?i)^ObjectTemplate\.(?:activeSafe|create) Sound (\S+)\s',block)
                        if not sound: continue
                        name=sound[1].lower()
                        if name not in seats and name not in engine_sounds and name not in horn_sounds: continue
                        match=re.search(r'(?im)^ObjectTemplate\.soundFilename[ \t]+"([^"]+)"', block)
                        if match:
                            extension='.ogg' if name in seats else '.wav'
                            cockpit.update(p.replace('\\', '/').lower() for p in match[1].split(',')
                                           if p.replace('\\', '/').lower().startswith('objects/') and p.lower().endswith(extension))
        client_archives=[p for p in (game/'Objects_client.zip', game/'Booster_client.zip') if p.is_file()]
        client_map={}
        for cz in client_archives:
            with ZipFile(cz) as client:
                for n in client.namelist():
                    client_map[('objects/'+n).lower()]=(cz,n)
        for name in sorted(cockpit):
            if name in client_map:
                cz,member=client_map[name]
                with ZipFile(cz) as client:
                    out.writestr(name,client.read(member))
        out.write(game/'Settings/Sound.con','Settings/Sound.con')
        defaults = (game/'Settings/Profiles/Default/Sound.con').read_text()
        volume = float(re.search(r'(?im)^game\.setMenuMusicVolume\s+(\d+)', defaults)[1])/100
        if int(re.search(r'(?im)^game\.setMusicOnOff\s+(\d+)', defaults)[1]) == 0:
            volume = 0.
        if not 0 <= volume <= 1:
            raise ValueError("Invalid BF2 music volume")
        default_profile = audio_profile.parents[1]/'Default/Audio.con' if audio_profile else None
        initial,reset=[],[]
        for key,fallback in (('Effects',1.),('Music',volume)):
            default=profile_volume(default_profile,key,fallback)
            current=profile_volume(audio_profile,key,default)
            reset.append(f'AudioSettings.set{key}Volume {default:g}\n')
            initial.append(f'AudioSettings.set{key}Volume {current:g}\n')
        out.writestr('Menu/MusicDefaults.con',''.join(initial))
        out.writestr('Menu/MusicReset.con',''.join(reset))
        out.writestr('Menu/MusicTracks.txt',''.join(f'{key}\t{value}\n' for key,value in scores.items()))
        for filename in sorted(wanted):
            entry = assets.getinfo(paths[filename])
            out.writestr(filename, assets.read(entry))
    temp.replace(destination)
    print(f'Packed {len(wanted)} original map and menu recordings')

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path)
    parser.add_argument('--audio-profile',type=Path)
    args=parser.parse_args()
    prepare(args.game, Path(__file__).resolve().parent/'prepared/Map_audio.zip', args.audio_profile)
