#!/usr/bin/env python3
"""Check first-layer connected exterior loops of the exported STL meshes."""
from pathlib import Path
import struct, json, itertools, math
from collections import defaultdict
def triangles(path):
    raw=path.read_bytes()
    count=struct.unpack_from("<I",raw,80)[0]
    assert len(raw)==84+count*50
    for i in range(count):
        row=struct.unpack_from("<12fH",raw,84+50*i)
        yield [row[j:j+3] for j in (3,6,9)]
def loops_at(tris,z):
    graph=defaultdict(set)
    for t in tris:
        points=[]
        for a,b in zip(t,t[1:]+t[:1]):
            if (a[2]<z<b[2]) or (b[2]<z<a[2]):
                f=(z-a[2])/(b[2]-a[2])
                points.append(tuple(round(a[k]+f*(b[k]-a[k]),5) for k in (0,1)))
        if len(points)==2 and points[0]!=points[1]:
            a,b=points;graph[a].add(b);graph[b].add(a)
    assert graph and all(len(n)==2 for n in graph.values()),("open slice",z)
    unused=set(graph);out=[]
    while unused:
        start=next(iter(unused));path=[start];prev=None;cur=start
        while True:
            nxt=next(v for v in graph[cur] if v!=prev)
            if nxt==start:break
            assert nxt in unused
            path.append(nxt);prev,cur=cur,nxt
        unused.difference_update(path);out.append(path)
    return out
def area(p):return abs(sum(a[0]*b[1]-b[0]*a[1] for a,b in zip(p,p[1:]+p[:1])))/2
def contains(poly,point):
    x,y=point;inside=False
    for a,b in zip(poly,poly[1:]+poly[:1]):
        if (a[1]>y)!=(b[1]>y) and x<(b[0]-a[0])*(y-a[1])/(b[1]-a[1])+a[0]:
            inside=not inside
    return inside
root=Path(__file__).resolve().parent;report={}
for path in sorted(root.glob("SummerLink-snap-*.stl")):
    if "coupon" in path.name:continue
    tris=list(triangles(path));expected=1
    # The area of all triangles lying on the build plane is the direct
    # contact footprint, not simply the minimum Z coordinate.
    bed=sum(area([(a[0],a[1]) for a in t]) for t in tris if all(abs(a[2])<1e-6 for a in t))
    samples=[]
    for z in (0.10,0.20,0.30):
        loops=loops_at(tris,z);outer=0;footprint=0
        for p in loops:
            depth=sum(contains(k,p[0]) for k in loops if k is not p)
            if depth%2==0:outer+=1;footprint+=area(p)
            else:footprint-=area(p)
        assert outer==expected,(path,z,outer)
        samples.append({"z_mm":z,"exterior_components":outer,"area_mm2":round(footprint,3)})
        # Broad contact footprint should be close to first-layer footprint.
        assert bed>=0.98*footprint,(path,bed,footprint)
    report[path.name]={"build_plane_contact_mm2":round(bed,3),"first_layer_sections":samples}
print(json.dumps(report,indent=2))
