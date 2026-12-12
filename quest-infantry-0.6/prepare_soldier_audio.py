"""Pack original PC soldier voices and impact sounds for infantry combat."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import argparse

def material_contact_audio(settings, archives, out):
    script = settings.read('Material/ImpactSounds.con')
    out.writestr('Common/Material/ImpactSounds.con', script)
    recordings = {}
    active = None
    for row in script.decode('latin1').splitlines():
        words = row.split(maxsplit=2)
        if not words:
            continue
        if words[0].lower() == 'objecttemplate.create':
            active = words[2] if len(words) == 3 and words[1].lower() == 'sound' else None
        elif words[0].lower() == 'objecttemplate.soundfilename' and active and len(words)>1:
            names = row.split(maxsplit=1)[1].strip().strip('"').split(',')
            recordings[active] = [name.strip() for name in names if name.strip()]
    if not recordings:
        raise ValueError('No original material contact sounds')
    original = {(mount+'/'+name).lower(): (archive, mount+'/'+name, name)
                for mount, archive in archives for name in archive.namelist()}
    for path in sorted({p.lower() for group in recordings.values() for p in group}):
        archive, mounted, name = original[path]
        out.writestr(mounted, archive.read(name))

def soldier_swimming_audio(soldiers, objects, out):
    paths = set()
    for name in soldiers.namelist():
        if not name.lower().endswith('_soldier.tweak'):
            continue
        owner = Path(name).stem.lower()
        roles = {'s_'+owner+suffix for suffix in ('_swim','_swim_still','_swim_sprint')}
        active = ''
        for line in soldiers.read(name).decode('latin1').lower().splitlines():
            words = line.split()
            if len(words)>=2 and words[0]=='objecttemplate.active':
                active = words[1]
            elif len(words)>=3 and words[0] in ('objecttemplate.activesafe','objecttemplate.create'):
                active = words[2]
            elif len(words)>=2 and words[0]=='objecttemplate.soundfilename' and active in roles:
                paths.update(path.strip().removeprefix('objects/') for path in line.split(None,1)[1].strip('"').split(','))
    members = {name.lower():name for name in objects.namelist()}
    for path in sorted(paths):
        name = members[path]
        out.writestr('Objects/'+name,objects.read(name))

def prepare(game, destination):
    temp = destination.with_suffix('.building')
    with ZipFile(game/'Common_server.zip') as settings, ZipFile(game/'Common_client.zip') as common, \
         ZipFile(game/'Objects_client.zip') as objects, \
         ZipFile(temp,'w',ZIP_DEFLATED) as out:
        out.writestr('Common/Sound/GameSounds.con', settings.read('Sound/GameSounds.con'))
        material_contact_audio(settings, [('Common',common),('Objects',objects)], out)
        with ZipFile(game/'Objects_server.zip') as soldiers:
            soldier_swimming_audio(soldiers,objects,out)
        for source, mount, directory in [(common,'Common','sound/die/'),(objects,'Objects','soldiers/common/sound/cough/')]:
            files=[name for name in source.namelist() if name.lower().startswith(directory) and name.lower().endswith('.wav')]
            if not files:raise ValueError('Missing original clips in '+directory)
            for name in files:
                out.writestr(mount+'/'+name,source.read(name))
    temp.replace(destination)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game',type=Path)
    prepare(parser.parse_args().game,Path(__file__).resolve().parent/'prepared/Soldier_audio.zip')
