from pathlib import Path
import io,struct,zipfile,shutil
import numpy as np

def pack_soldier(raw,game,dest):
    data=io.BytesIO(raw.read_bytes())
    magic=data.read(4)
    if magic not in (b'BQA0',b'BQA1',b'BQA2',b'BQA3',b'BQA4'):raise ValueError('Unknown soldier export')
    nv,ni,nr,nf,fps=struct.unpack('<IIIIf',data.read(20))
    directional=magic==b'BQA4'
    transitions=directional or magic==b'BQA3'
    full_stances=transitions or magic==b'BQA2'
    cycles=struct.unpack('<6f',data.read(24)) if full_stances else struct.unpack('<2f',data.read(8)) if magic==b'BQA1' else ()
    count=5 if directional else int(transitions)
    clips=[struct.unpack('<If',data.read(8)) for _ in range(count)]
    extra=sum(length for length,fade in clips)
    if any(not (2<=length<=120 and 0<=fade<=length/fps) for length,fade in clips):raise ValueError('Invalid prone transition')
    if any(not np.isfinite(c) or c<=0 for c in cycles):raise ValueError('Invalid soldier animation period')
    indices=np.frombuffer(data.read(ni*4),dtype='<u4');ranges=[];textures=[];names=[]
    with zipfile.ZipFile(game/'Objects_client.zip') as archive:
        lookup={n.lower().replace('\\','/'):n for n in archive.namelist()}
        for _ in range(nr):
            start,count=struct.unpack('<II',data.read(8));name=data.read(struct.unpack('<I',data.read(4))[0]).decode()
            if name not in names:
                key=name.lower().replace('\\','/');key=key.lstrip('/').removeprefix('objects/')
                found=lookup.get(key) or lookup.get(key+'.dds')
                if not found:raise RuntimeError('Original diffuse texture missing: '+name)
                dds=archive.read(found)
                if dds[:4]!=b'DDS ':raise ValueError('Expected original DDS at '+found)
                names.append(name);textures.append(dds)
            ranges.append((start,count,names.index(name)))
    vertices=np.frombuffer(data.read(),dtype='<f4').reshape(nf,nv,8)
    assert indices.max()<nv and np.isfinite(vertices).all()
    lo=vertices[:,:,:3].min(axis=(0,1));hi=vertices[:,:,:3].max(axis=(0,1))
    if not(1.3<hi[1]-lo[1]<2.3 and max(abs(lo).max(),abs(hi).max())<3):raise RuntimeError('Soldier bounds invalid: '+str((lo,hi)))
    assert nf==(288+extra if full_stances else 96)
    assert np.max(np.abs(vertices[:48,:,:3]-vertices[48:96,:,:3]))>.1, 'Walking graph did not change pose'
    with dest.open('wb') as file:
        version=7 if directional else 6 if transitions else 5 if full_stances else 4 if cycles else 3
        file.write(struct.pack('<4sIIIIIfI',f'BQA{version}'.encode(),version,nv,ni,nr,nf,fps,len(textures)))
        if cycles:file.write(struct.pack(f'<{len(cycles)}f',*cycles))
        for length,fade in clips:file.write(struct.pack('<If',length,fade))
        for dds in textures:file.write(struct.pack('<I',len(dds)));file.write(dds)
        for r in ranges:file.write(struct.pack('<III',*r))
        file.write(indices.tobytes())
        if full_stances:
            # UVs and vertices stationary throughout a sequence are stored once.
            # Motion samples retain every original float from the skinned mesh.
            uv=vertices[0,:,6:]
            if not np.all(vertices[:,:,6:]==uv):raise ValueError('Changing soldier UVs')
            file.write(uv.tobytes())
            sequences=list(vertices[:288].reshape(6,48,nv,8))
            offset=288
            for length,fade in clips:
                sequences.append(vertices[offset:offset+length]);offset+=length
            for seq in sequences:
                poses=seq[:,:,:6].view('<u4')
                changed=np.flatnonzero(np.any(poses[1:]!=poses[0],axis=(0,2))).astype('<u4')
                file.write(struct.pack('<I',len(changed)));file.write(changed.tobytes())
                file.write(poses[0].tobytes())
                file.write(poses[1:,changed,:].tobytes())
        else:file.write(vertices.tobytes())
    shutil.copyfile(raw.with_name('soldier.hitposes'),dest.with_suffix('.hitposes'))
    return {'vertices':nv,'triangles':ni//3,'frames':nf,'fps':fps,'cycles':cycles,'textures':names,'bounds':[lo.tolist(),hi.tolist()]}
