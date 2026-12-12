"""Import the owner's original monochrome BF2 Bink menus into indexed JPEG.

All original frames and timing are retained. BF2's menu clips contain luma
with empty chroma planes; use luma, as the original monochrome menu does.
Decode happens on the PC once, keeping Bink decoding off the Quest VR thread.
This is private owner content, not a redistributable asset package.
"""
from pathlib import Path
import argparse,av,hashlib,io,json,struct
from PIL import Image
ROOT=Path(__file__).resolve().parent
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--game',type=Path,default=Path('C:/BF2 VR PROJECT/Battlefield 2/mods/bf2'))
parser.add_argument('--output',type=Path,default=ROOT/'prepared')
parser.add_argument('--checks',type=Path,default=ROOT/'checks')
args=parser.parse_args()
SOURCE=args.game/'Movies'
reports={}
for name in ['menu','menu_loggedin']:
    source=SOURCE/(name+'.bik');target=args.output/(name+'.qmv')
    with av.open(str(source)) as movie:
        stream=movie.streams.video[0];rate=stream.average_rate
        frames=[];width=height=0
        for frame in movie.decode(stream):
            width,height=frame.width,frame.height
            gray=frame.to_ndarray(format='gray');image=Image.fromarray(gray)
            out=io.BytesIO();image.save(out,format='JPEG',quality=90,optimize=False);frames.append(out.getvalue())
        if not frames or width!=320 or height!=240:raise RuntimeError('Unexpected native menu video format')
        header=struct.pack('<4sIIIII',b'QMV1',width,height,rate.numerator,rate.denominator,len(frames))
        offset=len(header)+8*(len(frames)+1);offsets=[offset]
        for frame in frames:offset+=len(frame);offsets.append(offset)
        with target.open('wb') as out:
            out.write(header);out.write(struct.pack('<'+'Q'*len(offsets),*offsets))
            for frame in frames:out.write(frame)
        reports[name]={'sourceSha256':hashlib.sha256(source.read_bytes()).hexdigest(),'sha256':hashlib.sha256(target.read_bytes()).hexdigest(),'frames':len(frames),'rate':[rate.numerator,rate.denominator],'dimensions':[width,height],'bytes':target.stat().st_size,'audioStreams':len(movie.streams.audio)}
        print(name,reports[name],flush=True)
(args.checks/'original-menu-movies.json').write_text(json.dumps(reports,indent=2))
