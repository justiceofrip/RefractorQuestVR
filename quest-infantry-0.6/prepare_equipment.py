"""Pack a factionâ€™s original held/stowed models, arm poses, and textures."""
from pathlib import Path
import argparse,io,json,struct,zipfile,hashlib
import numpy as np
ROOT=Path(__file__).resolve().parent
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--mod',type=Path,default=Path('C:/BF2 VR PROJECT/Battlefield 2/mods/bf2'))
parser.add_argument('--army',default='us')
parser.add_argument('--output',type=Path,default=ROOT/'prepared')
parser.add_argument('--assets',type=Path,help='Directory produced by equipment_export')
parser.add_argument('--checks',type=Path,default=ROOT/'checks')
args=parser.parse_args()
if not args.army.isalnum():parser.error('Invalid army name')
GAME=args.mod
out=args.output
prefix='' if args.army=='us' else args.army+'-'
assets=args.assets or (ROOT/'assets' if not prefix else ROOT/'assets'/args.army)
textures=[];texture_ids={};batches=[];report=[]
with zipfile.ZipFile(GAME/'Objects_client.zip') as archive:
 lookup={n.lower().replace('\\','/'):n for n in archive.namelist()}
 def texture(name):
  key=name.lower().replace('\\','/').lstrip('/').removeprefix('objects/')
  if key not in texture_ids:
   found=lookup.get(key) or lookup.get(key+'.dds') or lookup.get(str(Path(key).with_suffix('.dds')).replace('\\','/'))
   if not found:raise RuntimeError('Original equipment texture missing: '+name)
   data=archive.read(found)
   if not data.startswith(b'DDS '):raise ValueError('Expected native equipment DDS: '+found)
   texture_ids[key]=len(textures);textures.append(data)
  return texture_ids[key]
 for line in (assets/'equipment-models.txt').read_text().splitlines():
  model,name=line.split();data=io.BytesIO((assets/f'{name}.raw').read_bytes())
  nv,ni,nr=struct.unpack('<III',data.read(12));v=np.frombuffer(data.read(nv*32),dtype='<f4').reshape(nv,8)
  indices=np.frombuffer(data.read(ni*4),dtype='<u4');assert np.isfinite(v).all() and indices.max()<nv
  for _ in range(nr):
   start,count=struct.unpack('<II',data.read(8));path=data.read(struct.unpack('<I',data.read(4))[0]).decode()
   mode,=struct.unpack("<I",data.read(4)); technique=data.read(struct.unpack("<I",data.read(4))[0]).decode()
   if mode not in (0,1,2):raise ValueError((name,technique,mode))
   if not count:continue
   tex=texture(path);unique,inverse=np.unique(indices[start:start+count],return_inverse=True)
   batches.append((int(model)|((mode+1)<<24),tex,v[unique].tobytes(),inverse.astype('<u4').tobytes()))
  report.append({'name':name,'model':int(model),'vertices':nv,'triangles':ni//3,'bounds':[v[:,:3].min(0).tolist(),v[:,:3].max(0).tolist()]})
 # Reuse original texture objects across held and stowed meshes.
 material_rows=(assets/'firstperson-materials.tsv').read_text().splitlines()
 with (out/(prefix+'held-poses.bfh')).open('wb') as poses:
  poses.write(struct.pack('<4sII',b'BFH1',1,len(material_rows)))
  for index,row in enumerate(material_rows):
   ident,mode,technique,path=row.split('\t');assert int(ident)==index
   poses.write(struct.pack('<II',texture(path),int(mode)))
  poses.write((assets/'firstperson.raw').read_bytes())
 if not prefix:
  with zipfile.ZipFile(out/'Equipment_audio.zip','w',zipfile.ZIP_DEFLATED,compresslevel=3) as audio:
   # All held-weapon WAVs are owner data. The runtime resolves names from the
   # registry, including shared files outside an individual weapon directory.
   for key,name in lookup.items():
    if key.startswith('weapons/handheld/') and key.endswith('.wav'):audio.writestr(name,archive.read(name))
if not prefix:
  # Wrench uses the native shared repair loop.
 with zipfile.ZipFile(GAME/'Common_client.zip') as archive,zipfile.ZipFile(out/'Equipment_audio.zip','a',zipfile.ZIP_DEFLATED) as audio:
  name=next(n for n in archive.namelist() if n.lower()=='sound/repair_loop.wav')
  audio.writestr('__common__/'+name,archive.read(name))
with (out/(prefix+'equipment.bfq')).open('wb') as file:
 file.write(struct.pack('<4sIIIIffff',b'BFQ1',1,len(textures),len(batches),2,1,0,0,0));file.write(bytes(16))
 for dds in textures:file.write(struct.pack('<I',len(dds)));file.write(dds)
 for model,tex,v,indices in batches:
  file.write(struct.pack('<IIII',model,tex,len(v)//32,len(indices)//4));file.write(v);file.write(indices)
(out/(prefix+'equipment-models.txt')).write_text((assets/'equipment-models.txt').read_text())
(args.checks/(prefix+'equipment-assets.json')).write_text(json.dumps({'models':report,'textures':list(texture_ids)},indent=2))
print('Prepared',len(report),'original items,',len(textures),'textures,',len(batches),'draw ranges')
