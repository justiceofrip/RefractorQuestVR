"""Build and verify an isolated ARM64 milestone, using the contributor signing key."""
from pathlib import Path
import argparse,hashlib,json,os,subprocess,zipfile
from build_host import build as prepare_host
ROOT=Path(__file__).resolve().parent;BASE=ROOT.parent/'quest-prototype';TC=BASE/'toolchain'
NDK=Path(os.environ['ANDROID_NDK_HOME'])
SDK=Path(os.environ['ANDROID_HOME'])
BT=Path(os.environ.get('BF2_BUILD_TOOLS',SDK/'build-tools/34.0.0'))
JDK=Path(os.environ['JAVA_HOME'])
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output',type=Path,default=ROOT/'dist',help='Directory for the signed candidate APK and build manifest')
parser.add_argument('--build-dir',type=Path,default=ROOT/'android-build',help='Separate Android compilation and menu tool directory')
args=parser.parse_args()
BUILD=args.build_dir.resolve();OUT=args.output.resolve();OUT.mkdir(parents=True,exist_ok=True)
env=os.environ.copy();env['JAVA_HOME']=str(JDK);env['PATH']=str(JDK/'bin')+os.pathsep+env['PATH']
def run(*args):subprocess.run([str(x) for x in args],cwd=ROOT,env=env,check=True)
panel_atlas=prepare_host(panel_only=True,output=BUILD/'pc-menu-tools')
run('cmake','-S',ROOT/'app','-B',BUILD,'-G','Ninja','-DCMAKE_TOOLCHAIN_FILE='+str(NDK/'build/cmake/android.toolchain.cmake'),'-DANDROID_ABI=arm64-v8a','-DANDROID_PLATFORM=android-29','-DANDROID_STL=c++_static','-DCMAKE_BUILD_TYPE=Release')
run('cmake','--build',BUILD,'--parallel','4')
unsigned=OUT/'unsigned.apk';aligned=OUT/'aligned.apk';apk=OUT/'BF2-Quest-Standalone-0.7.apk'
run(BT/'aapt2.exe','link','--manifest',ROOT/'app/AndroidManifest.xml','-I',SDK/'platforms/android-34/android.jar','-o',unsigned)
with zipfile.ZipFile(unsigned,'a',zipfile.ZIP_DEFLATED) as z:
    cue_source=Path(os.environ.get('BF2_RELOAD_AUDIO',ROOT/'reload_audio'))
    models=(ROOT/'app/pcvr/DetachableMagazineModels.inl').read_text().splitlines()
    for entry in models:
        model=json.loads(entry.rstrip(','))
        for cue in range(2):
            filename=f'{model}-{cue}.pcm'
            data=(cue_source/filename).read_bytes()
            if not data or len(data)%2 or len(data)>44100:
                raise ValueError(f'Invalid r194 reload sound {filename}')
            z.writestr('assets/reload_audio/'+filename,data)
    z.write(panel_atlas,'assets/vr-panel.bfg')
    z.write(panel_atlas.with_name('seat-wheel.rgba'),'assets/seat-wheel.rgba',compress_type=zipfile.ZIP_DEFLATED)
    z.write(BUILD/'libbf2quest.so','lib/arm64-v8a/libbf2quest.so',compress_type=zipfile.ZIP_STORED)
    z.write(ROOT/'flash-runtime/target/aarch64-linux-android/release/libobf2_flash.so','lib/arm64-v8a/libobf2_flash.so',compress_type=zipfile.ZIP_STORED)
    z.write(TC/'openxr_loader_for_android-1.1.63/prefab/modules/openxr_loader/libs/android.arm64-v8a/libopenxr_loader.so','lib/arm64-v8a/libopenxr_loader.so',compress_type=zipfile.ZIP_STORED)
run(BT/'zipalign.exe','-P','16','-f','4',unsigned,aligned)
key=Path(os.environ.get('BF2_QUEST_KEYSTORE',Path.home()/'.android/debug.keystore'))
if not key.is_file(): raise SystemExit('Set BF2_QUEST_KEYSTORE to your own keystore before signing.')
sign_cmd=[JDK/'bin/java.exe','-jar',BT/'lib/apksigner.jar','sign','--ks',key,'--ks-key-alias',os.environ.get('BF2_QUEST_ALIAS','androiddebugkey')]
ks_pass=os.environ.get('BF2_QUEST_KS_PASS','pass:android' if key.name=='debug.keystore' else '')
key_pass=os.environ.get('BF2_QUEST_KEY_PASS',ks_pass)
if ks_pass: sign_cmd+=['--ks-pass',ks_pass]
if key_pass: sign_cmd+=['--key-pass',key_pass]
sign_cmd+=['--out',apk,aligned]
run(*sign_cmd)
run(JDK/'bin/java.exe','-jar',BT/'lib/apksigner.jar','verify','--verbose',apk)
run(BT/'zipalign.exe','-c','4',apk);run(BT/'aapt2.exe','dump','badging',apk)
report={'apk':apk.name,'bytes':apk.stat().st_size,'sha256':hashlib.sha256(apk.read_bytes()).hexdigest(),'architecture':'arm64-v8a','version':7,'deviceTested':False,'purpose':'Standalone multi-map development build'}
(OUT/'build-manifest.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
