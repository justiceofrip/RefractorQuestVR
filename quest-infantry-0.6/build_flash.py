"""Build the original BF2 Flash menu runtime in this isolated Quest workspace."""
from pathlib import Path
import hashlib, json, os, subprocess, sys, shutil

ROOT=Path(__file__).resolve().parent
RUFFLE=ROOT/'reference/ruffle'
CRATE=ROOT/'flash-runtime'
TC=ROOT.parent/'quest-prototype/toolchain'
TARGET='aarch64-linux-android' if '--android' in sys.argv else 'x86_64-pc-windows-msvc'
NDK=(Path(os.environ['ANDROID_NDK_HOME'])/'toolchains/llvm/prebuilt/windows-x86_64') if TARGET.endswith('android') else None
JDK=Path(os.environ['JAVA_HOME']) if os.environ.get('JAVA_HOME') else None

def run(*args, **kw):
    return subprocess.run([str(a) for a in args],check=True,**kw)

def setup():
    patch=CRATE/'quest-ruffle.patch'
    patch_sha=hashlib.sha256(patch.read_bytes()).hexdigest()
    marker=CRATE/'patched.json'
    if marker.exists():
        info=json.loads(marker.read_text(encoding='utf-8'))
        if info.get('patchSha256')==patch_sha:
            return
        raise RuntimeError('quest-ruffle.patch changed since patched.json was written; reset reference/ruffle and remove patched.json')
    commit=subprocess.check_output(['git','-C',str(RUFFLE),'rev-parse','HEAD'],text=True).strip()
    expected=(ROOT/'reference/ruffle-commit.txt').read_text(encoding='utf-8-sig').strip()
    if commit!=expected: raise RuntimeError('Ruffle revision changed')
    # Complete, reviewable patch against the pinned commit, including sparse
    # workspace, exports and the BF2-specific gameswf compatibility changes.
    run('git','-C',RUFFLE,'apply','--check',patch)
    run('git','-C',RUFFLE,'apply',patch)
    marker.write_text(json.dumps({'ruffleCommit':commit,'patchSha256':patch_sha,'rust':'1.100.0','source':'https://github.com/ruffle-rs/ruffle','localPatches':'BF2 AVM1 bridge; native font/drawing compatibility; sparse workspace'},indent=2))

setup()
shutil.copyfile(CRATE/'bf2_bridge.rs',RUFFLE/'core/src/avm1/globals/bf2_bridge.rs')
shutil.copyfile(CRATE/'bf2_settings.rs',RUFFLE/'core/src/avm1/globals/bf2_settings.rs')
shutil.copyfile(CRATE/'bf2_video.rs',RUFFLE/'core/src/avm1/globals/bf2_video.rs')
shutil.copyfile(CRATE/'bf2_session.rs',RUFFLE/'core/src/avm1/globals/bf2_session.rs')
shutil.copyfile(CRATE/'bf2_loading.rs',RUFFLE/'core/src/avm1/globals/bf2_loading.rs')
env=os.environ.copy()
env.update(CARGO_INCREMENTAL='0',CARGO_BUILD_JOBS='4')
if JDK:
    env['JAVA_HOME']=str(JDK)
    env['PATH']=str(JDK/'bin')+os.pathsep+env['PATH']
if NDK:
    env['PATH']=str(NDK/'bin')+os.pathsep+env['PATH']
if TARGET.endswith('android'):
    env['CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER']=str(NDK/'bin/aarch64-linux-android29-clang.cmd')
    env['CC_aarch64_linux_android']=str(NDK/'bin/aarch64-linux-android29-clang.cmd')
    env['AR_aarch64_linux_android']=str(NDK/'bin/llvm-ar.exe')
    env['CARGO_TARGET_AARCH64_LINUX_ANDROID_RUSTFLAGS']='-C link-arg=-Wl,-z,max-page-size=16384'
log=ROOT/'checks'/f'flash-{TARGET}.log'
log.parent.mkdir(exist_ok=True)
with log.open('w',encoding='utf-8') as out:
    args=['cargo','rustc','--release','--target',TARGET,'--manifest-path',str(CRATE/'Cargo.toml')]
    if TARGET.endswith('android'):args+=['--','-C','link-arg=-Wl,-soname,libobf2_flash.so']
    result=subprocess.run(args,cwd=ROOT,env=env,stdout=out,stderr=subprocess.STDOUT)
print(log,flush=True)
sys.exit(result.returncode)
