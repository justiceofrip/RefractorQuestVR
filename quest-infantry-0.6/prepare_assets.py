"""Prepare shared interface resources, original recordings and game archives."""
from pathlib import Path
import argparse, json, shutil, zipfile
ROOT=Path(__file__).resolve().parent
from runtime_payload import discover_source_levels, runtime_assets

def prepare_shared(game,out,levels):
    out.mkdir(parents=True,exist_ok=True)
    with zipfile.ZipFile(out/'Interface.zip','w',zipfile.ZIP_DEFLATED,compresslevel=3) as interface:
        written=set()
        for archive,prefix in [('Menu_server.zip','Menu/'),('Menu_client.zip','Menu/'),('Fonts_client.zip','Fonts/')]:
            with zipfile.ZipFile(game/archive) as source:
                for name in source.namelist():
                    if name.endswith('/'):continue
                    target=prefix+name
                    if target.lower() in written:continue
                    content=source.read(name)
                    # Some original DIF headers have trailing tab columns. The
                    # pinned font parser expects the header token on its own line.
                    # Strip trailing whitespace only; glyph coordinates stay intact.
                    if target.lower().endswith('.dif'):
                        content=b'\n'.join(line.rstrip() for line in content.splitlines())+b'\n'
                    written.add(target.lower());interface.writestr(target,content)
        for folder in ['Localization/English','Settings']:
            for source in (game/folder).rglob('*'):
                if source.is_file():interface.write(source,source.relative_to(game).as_posix())
    with zipfile.ZipFile(game/'Objects_client.zip') as archive:
        lookup={n.lower():n for n in archive.namelist()}
        with zipfile.ZipFile(out/'Enemy_audio.zip','w',zipfile.ZIP_DEFLATED) as audio:
            sound='weapons/handheld/rurif_gp30/sounds/gp30_fire_3p.wav'
            audio.writestr(sound,archive.read(lookup[sound]))
    # M16's original shared audio remains available before equipment import.
    with zipfile.ZipFile(game/'Objects_client.zip') as archive,zipfile.ZipFile(out/'Weapon_audio.zip','w',zipfile.ZIP_DEFLATED) as audio:
        lookup={n.lower():n for n in archive.namelist()}
        for name in ['weapons/handheld/usrif_m203/sounds/m16_fire_1p_outdoor.wav',
                     'weapons/handheld/usrif_m4/sounds/stereo/m4_reload.wav',
                     'weapons/handheld/uspis_92fs/sounds/mono/trigger_click.wav']:
            audio.writestr(name,archive.read(lookup[name]))
    for name in ('Objects_server.zip','Booster_server.zip'):
        if name in runtime_assets(levels):
            shutil.copy2(game/name,out/name)

if __name__=='__main__':
    from pack_soldier import pack_soldier
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--game',type=Path,default=Path('C:/BF2 VR PROJECT/Battlefield 2/mods/bf2'))
    a=p.parse_args()
    out=ROOT/'prepared'
    levels=discover_source_levels(a.game)
    prepare_shared(a.game,out,levels)
    if 'Strike_at_Karkand' in levels:
        for kind in ('client','server'):
            shutil.copy2(a.game/'Levels/Strike_at_Karkand'/(kind+'.zip'),out/('Karkand_'+kind+'.zip'))
    report=pack_soldier(ROOT/'assets/soldier.raw',a.game,out/'mec-medic.bqa')
    (ROOT/'checks/soldier-assets.json').write_text(json.dumps(report,indent=2))
    print(json.dumps(report,indent=2))
