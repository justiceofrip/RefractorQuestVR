"""Read BF2's compiled grass templates, atlas UVs, material raster, and level settings."""
import io
import math
import random
import re
import struct
from collections import defaultdict
from array import array

def append_growth(stream, client):
    src = io.BytesIO(client.read("Undergrowth.dat"))
    def get(fmt):
        return struct.unpack("<" + fmt, src.read(struct.calcsize("<" + fmt)))
    def count():
        return get("I")[0]
    def string():
        return src.read(count()).decode("ascii")
    def write(fmt, *v):
        stream.write(struct.pack("<" + fmt, *v))
    cfg = client.read("Undergrowth.cfg").decode("ascii")
    def setting(name):
        return float(re.search(r"(?im)^" + name + r"\s+([.\d]+)", cfg)[1])
    write("5f", *(setting(v) for v in ("ViewDistance", "ViewDistanceFadeScale", "SwayScale", "LightingScale", "AlphaRef")))
    atlas = client.read("UndergrowthAtlas0.dds")
    write("I",len(atlas))
    stream.write(atlas)
    if count() != 2:
        raise ValueError("Unsupported compiled undergrowth")
    species = []
    materials = defaultdict(list)
    for _ in range(count()):
        string()
        material = count()
        get("f")
        for _ in range(count()):
            name, mesh, texture = string(), string(), string()
            params = get("10f")
            get("B")
            verts = [get("3f4Hf") for _ in range(count())]
            indices = get(str(count())+"H")
            if count() != 0 or not verts or max(indices) >= len(verts):
                raise ValueError("Invalid compiled undergrowth mesh " + name)
            materials[material].append(len(species))
            species.append((params, verts, indices))
    if src.read(1):
        raise ValueError("Unexpected undergrowth template data")
    write("I",len(species))
    for params, verts, indices in species:
        write("fI",params[8],len(verts))
        for x,y,z,u,v,_,__,sway in verts:
            write("6f",x,y,z,u/32767,v/32767,sway)
        write("I",len(indices))
        write(str(len(indices))+"H",*indices)
    raster = client.read("Undergrowth.raw")
    size = math.isqrt(len(raster))
    stream.seek(16)
    side, cell = struct.unpack("<If",stream.read(8))
    if size != side or side*side != len(raster):
        raise ValueError("Undergrowth and terrain grids differ")
    stream.seek(68)
    heights = array("f")
    heights.frombytes(stream.read(4*side*side))
    stream.seek(0,2)
    # BF2 stores material density, geometry and coverage. Generate the individual
    # clumps from a fixed seed so each eye, reboot and quality switch sees one layout.
    rng = random.Random(0x4b41524b)
    groups = defaultdict(list)
    for j in range(side-1):
        for i in range(side-1):
            for s in materials.get(raster[j*side+i],()):
                p = species[s][0]
                desired = p[6]*cell*cell
                n = int(desired) + (rng.random() < desired % 1)
                for _ in range(n):
                    u,v = rng.random(),rng.random()
                    x,z = (i+u-(side-1)/2)*cell,(j+v-(side-1)/2)*cell
                    a = j*side+i
                    y = ((1-u)*(1-v)*heights[a]+u*(1-v)*heights[a+1]
                         +(1-u)*v*heights[a+side]+u*v*heights[a+side+1])
                    angle = rng.random()*2*math.pi
                    scale = rng.uniform(min(p[2:4]),max(p[2:4]))
                    groups[(i//8,j//8,s)].append((x,y,z,scale,math.sin(angle),math.cos(angle)))
    write("I",len(groups))
    for (i,j,s), rows in sorted(groups.items()):
        write("4I",i,j,s,len(rows))
        for row in rows:
            write("6f",*row)
    print(f"Undergrowth imported {len(species)} compiled meshes and {sum(map(len,groups.values()))} clumps in {len(groups)} groups")

