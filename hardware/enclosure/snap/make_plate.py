#!/usr/bin/env python3
"""Build a simple two-object 3MF from binary STL meshes on Z=0."""
import struct, sys, zipfile, xml.etree.ElementTree as ET
from pathlib import Path
NS="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"
ET.register_namespace("",NS)
def tag(v):return "{"+NS+"}"+v
def mesh(path):
    b=path.read_bytes();n=struct.unpack_from("<I",b,80)[0]
    assert len(b)==84+50*n
    coords=[];lookup={};tris=[]
    for i in range(n):
        row=struct.unpack_from("<12fH",b,84+50*i)
        ids=[]
        for j in (3,6,9):
            p=tuple(round(v,6) for v in row[j:j+3])
            if p not in lookup:lookup[p]=len(coords);coords.append(p)
            ids.append(lookup[p])
        tris.append(ids)
    assert abs(min(v[2] for v in coords))<1e-6
    return coords,tris

def transform(x,y):return f"1 0 0 0 1 0 0 0 1 {x:.6f} {y:.6f} 0"
def main():
    if len(sys.argv)!=4:raise SystemExit("usage: make_plate.py BASE.stl LID.stl OUTPUT.3mf")
    files=[Path(a) for a in sys.argv[1:3]]
    m=ET.Element(tag("model"),unit="millimeter")
    resources=ET.SubElement(m,tag("resources"));build=ET.SubElement(m,tag("build"))
    next_x=4.0
    for i,f in enumerate(files,1):
        coords,tris=mesh(f);obj=ET.SubElement(resources,tag("object"),id=str(i),name=f.stem,type="model")
        me=ET.SubElement(obj,tag("mesh"));vs=ET.SubElement(me,tag("vertices"));ts=ET.SubElement(me,tag("triangles"))
        for x,y,z in coords:ET.SubElement(vs,tag("vertex"),x=str(x),y=str(y),z=str(z))
        for a,b,c in tris:ET.SubElement(ts,tag("triangle"),v1=str(a),v2=str(b),v3=str(c))
        # Position each independent object with an 8 mm gap; both sit on Z0.
        x0=min(v[0] for v in coords);x1=max(v[0] for v in coords);y0=min(v[1] for v in coords)
        ET.SubElement(build,tag("item"),objectid=str(i),transform=transform(next_x-x0,4-y0))
        next_x+=x1-x0+8
    content_types=b'<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>'
    rels=b'<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel0" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>'
    with zipfile.ZipFile(sys.argv[3],"w",zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml",content_types)
        z.writestr("_rels/.rels",rels)
        z.writestr("3D/3dmodel.model",ET.tostring(m,encoding="utf-8",xml_declaration=True))
if __name__=="__main__":main()
