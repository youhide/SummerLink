#!/usr/bin/env python3
"""Inspect exported binary STL topology and 3MF units; no slicer/fit claim."""
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
import zipfile
import math

def inspect_stl(path):
    raw = path.read_bytes()
    n, = struct.unpack_from("<I", raw, 80)
    assert len(raw) == 84 + n*50, path
    edges = Counter()
    directed = Counter()
    verts = set()
    graph = defaultdict(set)
    volume = 0.0
    for i in range(n):
        row=struct.unpack_from("<12fH",raw,84+50*i)
        points=[tuple(round(v,6) for v in row[j:j+3]) for j in (3,6,9)]
        assert len(set(points))==3 and all(math.isfinite(v) for p in points for v in p), path
        a,b,c=points
        cross=(b[1]*c[2]-b[2]*c[1],b[2]*c[0]-b[0]*c[2],b[0]*c[1]-b[1]*c[0])
        volume+=sum(a[j]*cross[j] for j in range(3))/6
        verts.update(points)
        for u,v in ((a,b),(b,c),(c,a)):
            edges[tuple(sorted((u,v)))]+=1
            directed[(u,v)]+=1
            graph[u].add(v);graph[v].add(u)
    assert set(edges.values())=={2}, (path,"non-manifold")
    assert all(directed[(u,v)]==directed[(v,u)]==1 for u,v in edges), (path,"orientation")
    remaining=set(verts);components=0
    while remaining:
        stack=[next(iter(remaining))];seen=set()
        while stack:
            v=stack.pop()
            if v not in seen:
                seen.add(v);stack.extend(graph[v]-seen)
        remaining-=seen;components+=1
    expected=2 if "latch-coupon" in path.name else 1
    assert components==expected and volume>0,(path,"unexpected shells or zero volume")
    mins=[min(v[i] for v in verts) for i in range(3)]
    maxs=[max(v[i] for v in verts) for i in range(3)]
    assert abs(mins[2])<0.001,(path,"not on bed")
    return {"triangles":n,"watertight":True,"printable_shells":components,
            "dimensions_mm":[round(maxs[i]-mins[i],3) for i in range(3)],
            "volume_mm3":round(volume,3)}

def inspect_3mf(path):
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None
        model=ET.fromstring(z.read("3D/3dmodel.model"))
    ns={"m":"http://schemas.microsoft.com/3dmanufacturing/core/2015/02"}
    assert model.attrib.get("unit","millimeter")=="millimeter"
    objects=model.findall("./m:resources/m:object",ns)
    items=model.findall("./m:build/m:item",ns)
    assert len(objects)==len(items)==2
    bounds=[];ntri=0;nverts=0
    for obj,item in zip(objects,items):
        assert obj.attrib["id"]==item.attrib["objectid"]
        trans=[float(v) for v in item.attrib["transform"].split()]
        assert trans[:9]==[1,0,0,0,1,0,0,0,1] and trans[11]==0
        verts=obj.findall(".//m:vertex",ns);tris=obj.findall(".//m:triangle",ns)
        xyz=[tuple(float(v.attrib[c]) for c in ("x","y","z")) for v in verts]
        graph=defaultdict(set);edges=Counter()
        for t in tris:
            a,b,c=(int(t.attrib[k]) for k in ("v1","v2","v3"))
            assert len({a,b,c})==3 and max(a,b,c)<len(xyz)
            for u,v in ((a,b),(b,c),(c,a)):
                graph[u].add(v);graph[v].add(u);edges[tuple(sorted((u,v)))]+=1
        assert set(edges.values())=={2}
        seen=set();stack=[0]
        while stack:
            v=stack.pop()
            if v not in seen:seen.add(v);stack.extend(graph[v]-seen)
        assert len(seen)==len(xyz)
        mins=[min(xyz[i][a]+trans[9+a] for i in range(len(xyz))) for a in range(3)]
        maxs=[max(xyz[i][a]+trans[9+a] for i in range(len(xyz))) for a in range(3)]
        assert abs(mins[2])<0.001 and min(mins)>=-0.001 and max(maxs)<150
        bounds.append([round(mins[0],3),round(maxs[0],3)])
        ntri+=len(tris);nverts+=len(verts)
    bounds.sort();assert bounds[1][0]-bounds[0][1]>=7.99
    return {"triangles":ntri,"vertices":nverts,"units":"millimeter","independent_objects":2,"gap_mm":round(bounds[1][0]-bounds[0][1],3),"both_on_build_plane":True}

root=Path(__file__).resolve().parent
out={}
for p in sorted(root.glob("SummerLink-*.stl")):out[p.name]=inspect_stl(p)
for p in sorted(root.glob("SummerLink-*.3mf")):out[p.name]=inspect_3mf(p)
assert len(out)==10
print(json.dumps(out,indent=2))
