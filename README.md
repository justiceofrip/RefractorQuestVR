# Refractor VR Portal — Battlefield 2 & Battlefield 2142 Quest Standalone

A unified, open-source **Meta Quest Standalone** OpenXR + GLES3 runtime and **3D VR Portal Hub** combining **Battlefield 2** and **Battlefield 2142** on a generalized Refractor 2 engine (`OpenBattlefield2`).

> **No proprietary game files are included.** Players prepare maps, meshes, walkers, and audio locally from their own PC installations of Battlefield 2 and/or Battlefield 2142.

---

## What's Inside

### 1. Fixed & Completed Battlefield 2 Quest Standalone
Built cleanly on top of the `BF2-Quest-Standalone 0.7` contributor source with critical bugfixes and completed combat/VR systems:
- **GitHub/Windows Portability**: Renamed OpenBattlefield2's Windows-reserved `src/con/` directory to `src/conscript/` so Windows contributors can `git clone`/`git add`/`git push` cleanly.
- **Critical Engine, Audio & Menu Bugfixes**:
  - Fixed Conquest `finalBleed` running 60x too fast (`objective.cpp`).
  - Clamped `roundElapsed` and capped 30Hz ground/aircraft physics ticks per frame to prevent headset stalls (`main.cpp`, `bf2_world.cpp`).
  - Enabled static-object projectile material mapping (`projectile_world.cpp`) and static surface impact audio loading (`bf2_world.cpp`).
  - Added `AAudio` disconnect recovery (`setErrorCallback`), proper oldest/quietest voice stealing (`game_voices.h`), and full voice reset on stop (`native_audio.cpp`).
  - Fixed Flash menu sRGB double-gamma (`menu_visual.cpp`), `Scene::draw` GL state leaks (`scene.h`), and Adreno depth-buffer writebacks (`eye_target.h`).
  - Fixed Ruffle bridge bugs: `General.con` profile-switch reload (`bf2_settings.rs`), in-game Video Apply (`bf2_video.rs`), dynamic team faction lookup (`bf2_loading.rs`), and dynamic `Global.con` music profile (`menu_music.cpp`).
  - Fixed Quest 2 / Quest Pro / Quest 3 / Quest 3S detection (`adb_bridge.py`, `AndroidManifest.xml`), `Install.py` `dist/` APK path & `/data/local/tmp` cleanup, `Booster_*.zip` audio scanning (`prepare_map_audio.py`), and 16KB-aligned uncompressed `.so` APK packaging (`build_android.py`).
- **Completed Gameplay & VR Systems** ([combat_systems.h](quest-infantry-0.6/app/combat_systems.h)):
  - Faction-agnostic item classifier supporting all BF2 (US/MEC/PLA/EU) and BF2142 (PAC/EU) weapons & gadgets.
  - Ballistic explosives & throwables: bouncing frag grenades, smoke clouds with LOS obscuration, rockets/M203 launchers with gravity & occluded splash damage, C4/RDX remote detonation, directional Claymores, vehicle-proximity AT mines, melee Knife, and Engineer Wrench vehicle repair.
  - Vehicle combat: per-seat weapon extraction from Refractor templates, trigger firing from armed driver/gunner seats, armor health, EMP disable, critical burn, destruction, and automatic pad respawn.
  - Open-seat passenger handheld weapons, Parachute deployment + steerable glide + fall damage, Team 1 playability, `MaxBots`/`BotSkill` tuning, and expanded physical manual reload across all detachable-magazine profiles.

### 2. Battlefield 2142 Standalone Port
Generalized the Refractor 2 engine and ported battle-tested vehicle, optic, and lobby systems from `BF2142VR`:
- **Dynamic Archive VFS & Level Loader** ([game_profile.h](quest-infantry-0.6/app/game_profile.h)): Mounts BF2142's 51 split `Objects/*_client.zip`, `Objects/*_server.zip`, `*_bp1_*.zip`, and `Sound_*.zip` archives via `ServerArchives.con`/`ClientArchives.con`, parses 5-argument `gameLogic.setKit` (light + heavy soldier armor), and auto-selects `gpm_sp` / `gpm_coop` / `gpm_cq` / `gpm_ti` gameplay modes.
- **BF2142 Gameplay Systems** ([bf2142_systems.h](quest-infantry-0.6/app/bf2142_systems.h)):
  - **122 verified vehicle seat roles** (`app/bf2142/VehicleProfiles.inl`) and **33 measured 1P optical sights** (`app/bf2142/GunOpticsProfiles.inl`).
  - **`MechLegs` bipedal walker controller** (L-5 Riesig `us_heavy_mech` & T-39 Bogatyr `as_heavy_mech` stride/stomp/torso turret physics).
  - **Hovertank antigrav & strafe controller** (Type 32 Nekomata `as_tank` / `as_hov_light`).
  - **Drop Pod Launcher** (`exitThroughPodLauncher` launch arc, terminal steering, safe touchdown).
  - **Titan Mode (`gpm_ti`) controller** (silo missiles -> shields -> 4 interior consoles -> reactor core -> 30s escape countdown + moving-Titan local-frame carrier transform).
  - **4-Class PAC/EU Kit & Unlock Resolver** mapping kits, heavy/light armor, and `ItemContainer Unlock*` branches into 7 physical VR body holsters.
- **BF2142 Standalone Exporter** ([bf2142_export.cpp](quest-infantry-0.6/host/bf2142_export.cpp)): Exports both articulated walker display meshes (`portal-walkers.bfls` — Riesig + Bogatyr) and standalone BF2142 map packs directly from an owned BF2142 install.

### 3. Unified 3D OpenXR Portal Hub
- **Single Quest App** ([portal_hub.h](quest-infantry-0.6/app/portal_hub.h), [portal_visual.h](quest-infantry-0.6/app/portal_visual.h)): Boots into a 3D OpenXR Portal Hangar featuring a dynamically themed floor grid (BF2 warm amber <-> BF2142 arctic cyan), live L-5 Riesig & T-39 Bogatyr 3D walkers flanking the bay, and a crisp `1280x720` laser-pointer console to browse BF2 & BF2142 maps, toggle Conquest/Singleplayer/Titan modes, choose Team 1/2, pick classes & Heavy Armor, launch straight into a match, open VR Settings, or jump into the Classic BF2 Flash Menu.

---

## Quick Start (Windows Host Build & Verification)

Requires Visual Studio 2022/2026 C++ Build Tools (with CMake & Ninja) and Python 3.11+.

```powershell
# Build all host tools/exporters and run all 7 CTest suites:
powershell -ExecutionPolicy Bypass -File .\Build-Host.ps1

# Also run live integration checks against your local BF2 and BF2142 installs:
powershell -ExecutionPolicy Bypass -File .\Build-Host.ps1 -Bf2Dir "D:\Games\Battlefield 2" -Bf2142Dir "D:\Games\Battlefield 2142"
```

### Prepare Unified Portal Assets (BF2 + BF2142)

```powershell
# Inspect discovered maps in both games:
python quest-infantry-0.6\prepare_portal.py --status --bf2 "D:\Games\Battlefield 2" --bf2142 "D:\Games\Battlefield 2142"

# Export BF2142 walkers + maps (and optionally full BF2 payload with --prepare-bf2):
python quest-infantry-0.6\prepare_portal.py --bf2 "D:\Games\Battlefield 2" --bf2142 "D:\Games\Battlefield 2142" --bf2142-level Suez_Canal --bf2142-level Camp_Gibraltar
```

### Build & Sideload Quest ARM64 APK

Set `JAVA_HOME` (JDK 17), `ANDROID_HOME` (SDK 34 + build-tools 34.0.0), `ANDROID_NDK_HOME` (NDK r27c), unpack Khronos OpenXR Android loader `1.1.63` to `quest-prototype/toolchain/openxr_loader_for_android-1.1.63`, and check out Ruffle at `quest-infantry-0.6/reference/ruffle` (commit in `reference/ruffle-commit.txt`):

```powershell
cd quest-infantry-0.6
cue-tools\prepare.cmd "D:\Games\Battlefield 2"
python build_flash.py --android
python build_android.py
python install_portal.py --portal-dir prepared-portal
```

---

## Credits & Licensing

- **BF2 Quest Standalone 0.7 contributor source** & **OpenBattlefield2** (MIT, see `quest-prototype/reference/OpenBattlefield2-*/LICENSE`)
- **BF2142VR** / **BFVR** (JayBiggsGMG, justiceofrip & contributors — MIT)
- **Ruffle** (Apache-2.0 / MIT, see `notices/Ruffle-LICENSE.md`)
- **Khronos OpenXR SDK** (`quest-prototype/reference/OpenXR-SDK-Source-*/LICENSE`)
