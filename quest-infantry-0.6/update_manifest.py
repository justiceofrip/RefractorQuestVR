"""Record the complete private runtime payload after all import steps finish."""
from pathlib import Path
import argparse, hashlib, json
from runtime_payload import LEVELS, RUNTIME_ASSETS, discover_source_levels, map_files, runtime_assets
ROOT=Path(__file__).resolve().parent
def update(levels=None, folder=None):
    folder=Path(folder) if folder is not None else ROOT/'prepared'
    actual={p.name for p in folder.iterdir() if p.is_file() and p.name not in {'manifest.json', 'manifest.json.pending'}}
    if levels is None:
        levels=[name for name in LEVELS if actual.intersection(map_files(name))]
    levels=set(levels)
    if not levels or levels.difference(LEVELS):
        raise RuntimeError('Prepare at least one supported BF2 single-player map.')
    assets=runtime_assets(levels)
    if assets-actual or actual-RUNTIME_ASSETS:
        raise RuntimeError(f'Unexpected runtime payload: missing={assets-actual}, extra={actual-RUNTIME_ASSETS}')
    report={'version':'0.7-development','privateOwnerAssets':True,'mapCoverage':[level for level in LEVELS if level in levels],
            'runtimeStatus':'private standalone SP16 development'}
    report['files']={}
    for name in sorted(assets):
        path=folder/name
        if path.stat().st_size<=0:
            raise RuntimeError('Empty prepared asset: '+name)
        with path.open('rb') as stream:
            report['files'][name]={'bytes':path.stat().st_size,'sha256':hashlib.file_digest(stream,'sha256').hexdigest()}
    tmp=folder/'manifest.json.pending'
    tmp.write_text(json.dumps(report,indent=2))
    tmp.replace(folder/'manifest.json')
    print(f'Runtime manifest: {len(assets)} files, {sum(f["bytes"] for f in report["files"].values())} bytes')
    return report
if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--game',type=Path,help='Base BF2 mod directory used for preparation')
    parser.add_argument('--output',type=Path,default=ROOT/'prepared')
    args=parser.parse_args()
    update(discover_source_levels(args.game) if args.game else None,args.output)
