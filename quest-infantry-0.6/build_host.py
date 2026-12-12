"""Build offline checks and original-asset exporter without changing the old prototype."""
from pathlib import Path
import os, subprocess
from prepare_vr_panel import prepare_fonts
ROOT=Path(__file__).resolve().parent
# Run in an x64 developer command prompt with CMake and Ninja on PATH.
CMAKE='cmake'
NINJA='ninja'
env=os.environ.copy()
def run(*args): subprocess.run([str(x) for x in args],cwd=ROOT,env=env,check=True)
def build(panel_only=False, output=None, angle=None, targets=()):
    if output is None:
        output=ROOT/'android-build/pc-menu-tools' if panel_only else ROOT/'host-build'
    configure=['-DBF2_ANGLE_DIR='+str(angle.resolve())] if angle else []
    run(CMAKE,'-S',ROOT/'host','-B',output,'-G','Ninja','-DCMAKE_BUILD_TYPE=Release',*configure)
    if panel_only or targets:
        targets=['--target','export_vr_text',*targets]
    run(CMAKE,'--build',output,'--parallel','4',*targets)
    atlas=output/'vr-panel.bfg'
    prepare_fonts(atlas)
    run(output/'export_vr_text.exe',atlas,output/'seat-wheel.rgba')
    return atlas

if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir',type=Path)
    parser.add_argument('--angle-dir',type=Path,help='Desktop GLES headers and import libraries')
    parser.add_argument('--target',action='append',default=[],help='Limit build to a required desktop check')
    args=parser.parse_args()
    build(output=args.build_dir.resolve() if args.build_dir else None,angle=args.angle_dir,targets=args.target)
