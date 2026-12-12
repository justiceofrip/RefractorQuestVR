"""Install only the separate BF2 Quest Infantry Test; never launch or stop apps."""
from pathlib import Path
import hashlib,json,shlex,sys,struct,tempfile
import adb_bridge as adb
from runtime_payload import LEVELS, RUNTIME_ASSETS, SHARED_ASSETS, map_files, runtime_assets
ROOT=Path(__file__).resolve().parent
PKG='com.gawkyorange5.bf2quest.infantry';TARGET='files'
EXPECTED=RUNTIME_ASSETS
CATALOG='installed-maps.txt'
q=shlex.quote
def sha(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def private_copy(source,name):
    if name not in EXPECTED and name!=CATALOG:raise RuntimeError('Unexpected private data filename')
    # Shell-v2 binary stdin, no PTY/text conversion and no shared-storage bridge.
    # Only this debuggable test app's UID writes its own private files directory.
    command='run-as '+PKG+' sh -c '+q('cat > files/'+name+'.pending')
    with adb.transport() as socket:
        adb.request(socket,'shell,v2,raw:'+command)
        with source.open('rb') as f:
            while block:=f.read(65536):socket.sendall(struct.pack('<BI',0,len(block))+block)
        socket.sendall(struct.pack('<BI',4,0))
        messages=[]
        while True:
            kind,size=struct.unpack('<BI',adb.read(socket,5));data=adb.read(socket,size)
            if kind==3:
                if not data or data[0]!=0:raise RuntimeError('Private transfer failed: '+b''.join(messages).decode(errors='replace'))
                break
            if kind in (1,2):messages.append(data)
def verify_payload(directory, manifest):
    files = manifest.get('files')
    if not isinstance(files, dict) or set(files) - EXPECTED:
        raise RuntimeError('Unexpected data file list; nothing installed')
    coverage = manifest.get('mapCoverage')
    if coverage is None:
        coverage = [folder for folder in LEVELS if set(map_files(folder)).intersection(files)]
    if not isinstance(coverage, list) or any(not isinstance(folder, str) or folder not in LEVELS for folder in coverage):
        raise RuntimeError('Unexpected map in mapCoverage; nothing installed')
    verified = {}
    for name in sorted(runtime_assets(coverage)):
        info = files.get(name)
        path = directory / name
        if not isinstance(info, dict) or type(info.get('bytes')) is not int or info['bytes'] <= 0:
            continue
        try:
            if path.stat().st_size == info['bytes'] and sha(path) == info.get('sha256'):
                verified[name] = info
        except OSError:
            continue
    missing_shared = SHARED_ASSETS.difference(verified)
    if missing_shared:
        raise RuntimeError('Local data verification failed for required game files: '+', '.join(sorted(missing_shared)))
    maps = []
    skipped = {}
    for folder in LEVELS:
        if folder in coverage:
            missing = runtime_assets([folder]).difference(verified)
            if missing:
                skipped[folder] = sorted(missing)
            else:
                maps.append(folder)
    if not maps:
        raise RuntimeError('No complete supported single-player map found; nothing installed. Prepare data from your Battlefield 2 base game.')
    included = runtime_assets(maps)
    return maps, skipped, {name:verified[name] for name in sorted(included)}


def copy_verified(source, name, expected):
    target=TARGET+'/'+name
    def remote_hash(path):
        result=adb.shell('run-as '+PKG+' sha256sum '+q(path)).split()
        return result[0] if result else None
    if remote_hash(target)==expected:
        return
    print('Transferring '+name,flush=True)
    private_copy(source,name)
    if remote_hash(target+'.pending')!=expected:
        raise RuntimeError('Private transfer hash failed: '+name)
    moved=adb.shell('run-as '+PKG+' mv '+q(target+'.pending')+' '+q(target)+'; echo MOVE_EXIT:$?')
    if 'MOVE_EXIT:0' not in moved or remote_hash(target)!=expected:
        raise RuntimeError('Could not finish verified private transfer: '+name)


def install(*, data_dir=None, apk=None, build_manifest=None, result_file=None):
    data_dir = Path(data_dir) if data_dir is not None else ROOT/'data'
    default_apk_dir = ROOT/'dist' if (ROOT/'dist/BF2-Quest-Standalone-0.7.apk').is_file() else ROOT
    apk = Path(apk) if apk is not None else default_apk_dir/'BF2-Quest-Standalone-0.7.apk'
    build_manifest = Path(build_manifest) if build_manifest is not None else default_apk_dir/'build-manifest.json'
    result_file = Path(result_file) if result_file is not None else ROOT/'install-result.json'
    manifest = json.loads((data_dir/'manifest.json').read_text())
    build = json.loads(build_manifest.read_text())
    if sha(apk)!=build['sha256']:raise RuntimeError('APK verification failed; nothing installed')
    maps,skipped,files=verify_payload(data_dir,manifest)
    for folder,missing in skipped.items():
        print(f'Skipping {folder}: missing or damaged '+', '.join(missing),flush=True)
    print(f'Verified package, {len(files)} files, and {len(maps)} playable maps.',flush=True)
    adb.devices()  # Validate the selected, authorised device without printing its identifier.
    activity=adb.shell('dumpsys activity activities | grep topResumedActivity')
    if PKG+'/' in activity:raise RuntimeError('Close BF2 Quest Infantry Test before installing this update. Other apps can remain open.')
    temp='/data/local/tmp/bf2quest-standalone-07-install.apk';adb.push(apk,temp)
    try:
        result=adb.shell('pm install -r '+q(temp));print(result,flush=True)
        if 'Success' not in result:raise RuntimeError('APK installation failed')
    finally:
        adb.shell('rm -f '+q(temp))
    # Internal files avoid the different external-storage mount namespaces of
    # run-as and a normal Android Activity. No VR launch is needed to prepare it.
    result=adb.shell('run-as '+PKG+' mkdir -p '+q(TARGET)+'; echo CREATE_EXIT:$?')
    if 'CREATE_EXIT:0' not in result:raise RuntimeError('Could not create app-owned data directory: '+result)
    report={'package':PKG,'apkSha256':build['sha256'],'launched':False,'stoppedOtherApps':False,
            'maps':maps,'skippedMaps':skipped,'files':[]}
    for name,info in files.items():
        copy_verified(data_dir/name,name,info['sha256'])
        report['files'].append({'name':name,'sha256':info['sha256'],'appReadable':True})
    rows=['\t'.join([folder, *(str(files[n]['bytes']) for n in map_files(folder))]) for folder in maps]
    with tempfile.TemporaryDirectory() as scratch:
        catalog=Path(scratch)/CATALOG
        catalog.write_bytes(('\n'.join(rows)+'\n').encode('ascii'))
        copy_verified(catalog,CATALOG,sha(catalog))
    report['installed']=True
    result_file.write_text(json.dumps(report,indent=2))
    print('Installed and verified. When ready, open BF2 Quest Infantry Test in Unknown Sources. Your older BF2 Engine Test remains installed.',flush=True)
if __name__=='__main__':
    try:install()
    except Exception as error:print('INSTALL STOPPED:',error);sys.exit(1)
