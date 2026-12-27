import bpy
from math import pi
from mathutils import Vector
from pathlib import Path
root=Path(__file__).resolve().parent
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
def material(name, rgba):
    m=bpy.data.materials.new(name);m.diffuse_color=rgba;return m
charcoal=material('Graphite matte',(0.115,0.145,0.18,1))
teal=material('SummerLink teal',(0.07,0.49,0.49,1))
green=material('Illustrative PCB envelope',(0.07,0.26,0.14,1))
silver=material('Illustrative USB shells',(0.70,0.72,0.76,1))
def stl(name, x, lid=False, lift=0):
    bpy.ops.wm.stl_import(filepath=str(root/name))
    o=bpy.context.object;o.name=name
    o.location.x=x
    if lid:
        o.rotation_euler.x=pi;o.location.z=14.1+lift
    o.data.materials.clear();o.data.materials.append(teal if lid else charcoal)
    return o
def block(name,xyz,dim,mat):
    bpy.ops.mesh.primitive_cube_add(size=1,location=xyz)
    o=bpy.context.object;o.name=name;o.dimensions=dim
    o.data.materials.append(mat)
    bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
    b=o.modifiers.new('Illustrative edge bevel','BEVEL');b.width=.35;b.segments=2
    o.modifiers.new('Normals','WEIGHTED_NORMAL')
for x,lift in [(-30,0),(30,20)]:
    stl('SummerLink-snap-base-57x28.stl',x);stl('SummerLink-snap-lid-57x28.stl',x,True,lift)
# PCB envelope only, not representation of a specific commercial board.
bx=30; y0=-65.1/2+1.8+2; z=5.0
block('Illustrative board envelope',(bx,y0+28.5,z+.8),(28,57,1.6),green)
block('Illustrative shield',(bx,y0+42,z+3.0),(20,16,2.7),silver)
for shift in [-7,7]:
    block('Illustrative port',(bx+shift,y0+2,z+3.2),(8,7,3.2),silver)
    block('Illustrative port',(-30+shift,y0+2,z+3.2),(8,7,3.2),silver)
# Neutral studio floor.
floor=material('Floor',(0.055,0.072,0.095,1))
block('Studio floor',(0,0,-0.4),(400,400,0.4),floor)
scene=bpy.context.scene
scene.render.engine='BLENDER_WORKBENCH'
scene.display.shading.light='STUDIO'
scene.display.shading.studiolight_rotate_z=0.45
scene.display.shading.color_type='MATERIAL'
scene.display.shading.show_shadows=True
scene.display.shading.show_cavity=True
scene.display.shading.cavity_type='BOTH'
scene.display.shading.curvature_ridge_factor=1.15
scene.display.shading.curvature_valley_factor=1.3
scene.display.shading.show_specular_highlight=True
scene.display.shading.background_type='WORLD'
scene.world.color=(0.045,0.06,0.085)
bpy.ops.object.camera_add(location=(120,-160,145))
cam=bpy.context.object;cam.rotation_euler=(Vector((0,0,10))-cam.location).to_track_quat('-Z','Y').to_euler()
cam.data.type='ORTHO';cam.data.ortho_scale=136;scene.camera=cam
scene.render.resolution_x=1600;scene.render.resolution_y=1150;scene.render.resolution_percentage=100
scene.render.image_settings.file_format='PNG'
scene.render.filepath=str(root/'SummerLink-snap-preview.png')
bpy.ops.render.render(write_still=True)
