# Battlefield 2 VR - Quest standalone contributor source

This is a snapshot of the 0.7 single-player development project. The historical folder name is quest-infantry-0.6. Keep the two project folders side by side.

## Where to start

- **Headset runtime** — quest-infantry-0.6/app/main.cpp contains the Android NativeActivity, OpenXR frame loop and controller input. The other files in app implement rendering, gameplay, audio and VR interactions. app/pcvr contains the shared pose and control definitions used by this snapshot.
- **Menus** — app/menu_controls.cpp and app/vr_settings_panel.cpp handle VR controls and settings. flash-runtime contains the Rust bridge and patches for the original BF2 menu.
- **Game data** — prepare_installed.py coordinates the import from an installed game. host contains the C++ exporters. levels.inc is the BF2 map catalog. launcher/quest_backend.py and Install.py show the PC side of deployment.
- **Engine** — quest-prototype/engine-port builds the pinned OpenBattlefield2 modules. Those sources and their license are in quest-prototype/reference. The project's CMake extensions are in quest-infantry-0.6/engine*.cmake.

For Battlefield 2142, start with the frame loop, controller handling and Android build glue. The import profiles, gameplay definitions, menus and map catalog target Battlefield 2. This archive has not been tested with Battlefield 2142 assets.

## First build on Windows

Open an x64 Native Tools Command Prompt with the Visual Studio C++ build tools, CMake 3.24+ and Ninja on PATH. From the extracted folder run the following.

~~~bat
cd quest-infantry-0.6
cmake -S host -B host-build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build host-build --target menu_controls_checks seat_wheel_checks
ctest --test-dir host-build -R pcvr_menu_controls --output-on-failure
python build_host.py --target menu_controls_checks
host-build\seat_wheel_checks.exe host-build\seat-wheel.rgba
~~~

The menu and seat wheel checks run without game data or a headset. The Python step generates the wheel atlas from Windows GDI. Other host tools can be compiled from the same build directory. Asset-dependent checks need the corresponding locally imported files.

## Android build inputs

1. Use Windows x64, Python 3.11+, Git, JDK 17, the Android SDK platform 34, build-tools 34.0.0, NDK r27c, and Rust with the aarch64-linux-android target. Set JAVA_HOME, ANDROID_HOME and ANDROID_NDK_HOME. Keep CMake, Ninja and Cargo on PATH. The original Rust build records version 1.100.0.
2. Unzip the Khronos OpenXR Android loader 1.1.63 AAR to quest-prototype/toolchain/openxr_loader_for_android-1.1.63 so its prefab/modules directory is directly inside. quest-prototype/toolchain.json records upstream archive URLs and checksums. The pinned xr_linear.h header is included.
3. Clone https://github.com/ruffle-rs/ruffle into quest-infantry-0.6/reference/ruffle, check out the revision recorded in reference/ruffle-commit.txt, then initialize its Git submodules. build_flash.py applies the supplied patch to this checkout.
4. From quest-infantry-0.6 run cue-tools\prepare.cmd "D:\Games\Battlefield 2" using your own game folder. This makes the audio cues from your local install. The reusable import code likewise reads maps, meshes, textures and audio from your installation.
5. Run python build_flash.py --android and then python build_android.py. The APK goes in dist. The signing step uses your Android debug keystore, or set BF2_QUEST_KEYSTORE and BF2_QUEST_ALIAS for your own developer key. A separately signed APK cannot update an installation signed with the project key.
6. For the full asset import, use 64-bit Python with numpy, Pillow and av (PyAV) installed. Run python build_host.py to build the host exporters. Run python prepare_installed.py --help for supported options and converter requirements. The launcher backend sources describe the Windows deployment flow. The player-facing release launcher is packaged separately.

This snapshot is for source collaboration. It contains no retail game files, prepared map packs, APKs, signing keys, or SDK installations. Original component notices are included beside the sources and in notices/. The export uses local developer tools and a contributor-owned key. The generated VR menu reference includes are checked in so the host tools can build independently of the PCVR repository.
