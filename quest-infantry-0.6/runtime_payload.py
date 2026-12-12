"""The complete runtime payload, shared by preparation and USB installation."""
import re
import zipfile
import xml.etree.ElementTree as ET
from pathlib import Path

LEVELS = {}
for line in Path(__file__).with_name('levels.inc').read_text().splitlines():
    match = re.fullmatch(r'BF2_LEVEL\("([A-Za-z0-9_]+)", "([a-z0-9_]+)", "([A-Za-z0-9_]+)"\)', line)
    if not match:
        raise ValueError(f'Invalid level entry: {line}')
    folder, stem, archive = match.groups()
    LEVELS[folder] = (stem, archive)

EURO_FORCE = frozenset({'GreatWall', 'Taraba_Quarry', 'OperationSmokeScreen'})
ARMORED_FURY = frozenset({'OperationHarvest', 'OperationRoadRage', 'Midnight_Sun'})
BOOSTER_LEVELS = EURO_FORCE | ARMORED_FURY
EU_ASSETS = frozenset({'eu-medic.bqa', 'eu-medic.hitposes', 'eu-equipment.bfq',
                       'eu-held-poses.bfh', 'eu-equipment-models.txt'})
SHARED_ASSETS = frozenset({
    'Enemy_audio.zip', 'Equipment_audio.zip', 'equipment-models.txt', 'equipment.bfq', 'held-poses.bfh',
    'Interface.zip', 'CombatGraphics.zip', 'mec-medic.bqa',
    'menu_loggedin.qmv', 'menu.qmv', 'Objects_server.zip', 'OriginalMenu.zip',
    'mec-medic.hitposes', 'us-medic.hitposes', 'ch-medic.bqa', 'ch-medic.hitposes',
    'materialManagerSettings.con', 'materialManagerDefine.con', 'Soldier_audio.zip', 'Map_audio.zip',
    'Weapon_audio.zip', 'us-medic.bqa', 'karkand-flags.bfq', 'round-settings.con', 'infantry-round.con',
})


def map_files(folder):
    """Stable order used by the on-device map catalog."""
    stem, archive = LEVELS[folder]
    return stem+'.bfq', stem+'-visible-templates.txt', archive+'_client.zip', archive+'_server.zip'


def runtime_assets(levels):
    levels = frozenset(levels)
    files = SHARED_ASSETS.union(*(map_files(folder) for folder in levels))
    if levels & BOOSTER_LEVELS:
        files = files.union({'Booster_server.zip'})
    if levels & EURO_FORCE:
        files = files.union(EU_ASSETS)
    return files


RUNTIME_ASSETS = runtime_assets(LEVELS)


def discover_source_levels(mod_dir, *, base_only=False):
    """Inspect only explicitly supported SP16 maps under the BF2 mod root."""
    mod_dir = Path(mod_dir)
    if mod_dir.name.lower() != 'bf2':
        raise ValueError('Select the base Battlefield 2 mods/bf2 folder.')

    def readable_archive(path):
        try:
            with zipfile.ZipFile(path) as archive:
                return bool(archive.namelist())
        except (OSError, zipfile.BadZipFile):
            return False

    boosters = not base_only and all(readable_archive(mod_dir / f'Booster_{side}.zip') for side in ('client', 'server'))
    available = []
    for folder in LEVELS:
        if folder in BOOSTER_LEVELS and not boosters:
            continue
        base = mod_dir / 'Levels' / folder
        if not readable_archive(base / 'client.zip'):
            continue
        try:
            description = ET.parse(base / 'Info' / (folder + '.desc')).getroot()
            if description.tag != 'map' or not any(mode.get('players') == '16' and mode.get('ai') == '1'
                                                    for mode in description.findall('./modes/mode/maptype')):
                continue
            with zipfile.ZipFile(base / 'server.zip') as server:
                files = {name.replace('\\', '/').lower(): name for name in server.namelist()}
                layout = files.get('gamemodes/sp1/16/gameplayobjects.con')
                if layout and server.read(layout).strip():
                    available.append(folder)
        except (OSError, zipfile.BadZipFile, ET.ParseError):
            continue
    return tuple(available)
