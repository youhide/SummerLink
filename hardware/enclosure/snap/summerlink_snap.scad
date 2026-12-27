// SummerLink compact tool-free prototype. Units: millimetres.
// No screws, inserts, adhesive, or separate fasteners. Validate on an
// exact UNPOWERED board; physical snap durability and fit are untested.
part="base"; // [base,lid,fit_coupon,latch_coupon,plate,assembly,exploded]
pcb_length=57;
pcb_width=28;
pcb_thickness=1.6;
under_clearance=3.0;
top_clearance=5.5;
side_clearance=0.45;
end_clearance=1.0;
wall=1.8;
base_floor=2.0;
lid_thickness=2.0;
lip_depth=1.15;
lip_clearance=0.30;
edge_overlap=0.85;
usb_window_height=8.0;
usb_window_extra=2.5;
// Candidate PETG spring dimensions: tweak using latch coupon first.
clip_thickness=1.3;
clip_length=9.0;
clip_width=9.0;
clip_clearance=0.30;
clip_bite=0.55; // radial snap engagement, not a print tolerance.
notch_clearance=0.35;
notch_top_clearance=0.50;
edge_retainers=true;
front_stops=true;
engrave_label=true;
$fn=36;

side_channel=1.55;
front_gap=2;
rear_gap=2.5;
body_w=pcb_width+2*(side_clearance+side_channel+wall);
body_l=pcb_length+front_gap+rear_gap+2*wall;
radius=3.4;
board_y0=-body_l/2+wall+front_gap;
board_y1=board_y0+pcb_length;
pcb_z=base_floor+under_clearance;
body_h=max(pcb_z+pcb_thickness+top_clearance,pcb_z+usb_window_height-0.9);
usb_w=min(body_w-2*(wall+0.75),pcb_width+usb_window_extra);
usb_z=max(base_floor,pcb_z-0.9);
support_y=[board_y0+6,board_y1-16];
guide_x=pcb_width/2+side_clearance;
clip_y=board_y0+pcb_length*0.42;
hook_top=-clip_length+2.15;
hook_tip=-clip_length+1.70;
notch_z0=body_h-clip_length-0.10;
notch_z1=body_h+hook_top+notch_top_clearance;
clip_x=body_w/2+clip_clearance;
max_w=body_w+2*(clip_clearance+clip_thickness+0.55);
assert(pcb_length>=48 && pcb_length<=80);
assert(pcb_width>=21 && pcb_width<=34);
assert(under_clearance>=2.5 && top_clearance>=3);
assert(clip_length>=6.5 && clip_length<body_h-0.6);
assert(clip_bite>0 && clip_bite<wall-0.55);
assert(clip_clearance>=0.2 && notch_clearance>=0.15);
assert(usb_w>=pcb_width);

module round_box(w,l,h,r) {
    hull() for(x=[-w/2+r,w/2-r],y=[-l/2+r,l/2-r])
        translate([x,y,0]) cylinder(r=r,h=h);
}
module slot(w,l,h) {
    hull() for(y=[-l/2+w/2,l/2-w/2])
        translate([0,y,0]) cylinder(d=w,h=h,$fn=24);
}
module support(){
    for(side=[-1,1],y=support_y) {
        scale([side,1,1])
            translate([pcb_width/2-edge_overlap,y-2.5,base_floor-0.02])
                cube([edge_overlap+side_clearance+side_channel+0.18,5,under_clearance+0.02]);
        scale([side,1,1])
            translate([guide_x,y-2.5,pcb_z-0.03])
                cube([0.9,5,pcb_thickness+0.65]);
    }
    // End stops only on the bare substrate edge; no screw or glue.
    if(front_stops) for(side=[-1,1])
        translate([side*(pcb_width/2-0.7)-0.9,board_y0-end_clearance-0.6,base_floor-0.02])
            cube([1.8,0.6,under_clearance+pcb_thickness+0.12]);
    for(side=[-1,1])
        translate([side*(pcb_width/2-1.6)-1.3,board_y1+end_clearance,base_floor-0.02])
            cube([2.6,1.2,under_clearance+pcb_thickness+0.32]);
}
module notch_right() {
    // Recess is open to the outside; a remaining wall protects the
    // board. The hook doesn't enter the electronics compartment.
    translate([body_w/2-clip_bite-notch_clearance,clip_y-clip_width/2-notch_clearance,notch_z0])
        cube([clip_bite+notch_clearance+0.35,clip_width+2*notch_clearance,notch_z1-notch_z0]);
}
module base() {
    difference(){
        union(){
            difference(){
                round_box(body_w,body_l,body_h,radius);
                translate([0,0,base_floor])round_box(body_w-2*wall,body_l-2*wall,body_h+0.3,radius-wall);
            }
            support();
        }
        translate([-usb_w/2,-body_l/2-.3,usb_z])
            cube([usb_w,wall+0.6,body_h-usb_z+0.3]);
        notch_right();mirror([1,0,0])notch_right();
        // Keep both broad print faces flat. Move wordmark to the
        // vertical side wall, where it cannot create first-layer islands.
        if(engrave_label)
            translate([body_w/2-.40,board_y0+10,6.9])
                rotate([90,0,90])linear_extrude(height=.55)
                    text("SUMMERLINK",size=1.8,halign="center",valign="center",font="Liberation Sans:style=Bold");
        for(side=[-1,1],y=[board_y1-13,board_y1-8,board_y1-3])
            translate([side*(body_w/2)-wall*1.5,y,pcb_z+pcb_thickness+1.0])
                rotate([0,90,0])slot(1.8,4,wall*3);
    }
}
module xz_prism(coords,w) {
    // Extrude the clip profile along y.
    translate([0,clip_y+w/2,0])rotate([90,0,0])
        linear_extrude(height=w)polygon(coords);
}
module clip_right(){
    // Nine-millimetre cantilever with a broad root and shallow tapered
    // detent. Two fingers pull the external tabs slightly outwards to
    // release; the tab never bears against the PCB.
    inner=clip_x;
    outer=clip_x+clip_thickness;
    xz_prism([
        [body_w/2-0.85,lid_thickness],
        [outer+0.15,lid_thickness],
        [outer,-clip_length],
        [inner,-clip_length],
        [inner-clip_bite-clip_clearance,hook_tip],
        [inner-clip_bite-clip_clearance,hook_top-0.10],
        [inner,hook_top+0.70],
        [inner,0],
        [body_w/2-0.85,0]
    ],clip_width);
    // Small finger lip on the outer face; no tool needs to enter a vent.
    xz_prism([[outer-.05,-clip_length+0.4],[outer+0.55,-clip_length+1.05],
              [outer+0.55,-clip_length+1.8],[outer-.05,-clip_length+2.3]],clip_width-2);
}
module lid(){
    difference(){
        union(){
            round_box(body_w,body_l,lid_thickness,radius);
            translate([0,0,-lip_depth])difference(){
                round_box(body_w-2*(wall+lip_clearance),body_l-2*(wall+lip_clearance),lip_depth+0.03,max(1,radius-wall-lip_clearance));
                translate([0,0,-.05])round_box(body_w-2*(wall+lip_clearance+.65),body_l-2*(wall+lip_clearance+.65),lip_depth+.2,max(.6,radius-wall-lip_clearance-.65));
            }
            clip_right();mirror([1,0,0])clip_right();
            if(edge_retainers)for(side=[-1,1],y=support_y) {
                h=body_h-pcb_z-pcb_thickness-.35;
                scale([side,1,1])
                    translate([pcb_width/2-edge_overlap,y-2.4,-h])
                        cube([edge_overlap+.15,4.8,h+.05]);
            }
        }
        translate([-usb_w/2,-body_l/2-.2,-lip_depth-.1])
            cube([usb_w,wall+front_gap+.5,lip_depth+.13]);
        for(x=[-10,-5,0,5,10])
            translate([x,board_y1-9,-.2])slot(2,11,lid_thickness+.4);

    }
}
module fit_coupon(){
    intersection(){base();translate([-body_w/2-1,support_y[0]-4,-.1])cube([body_w+2,8,body_h+.2]);}
}
module latch_coupon(){
    // Two short matching strips, correctly oriented and separated on the
    // bed. Print this in the intended material before the full case.
    intersection(){base();translate([-body_w/2-1,clip_y-6,-.1])cube([body_w+2,12,body_h+.2]);}
    translate([max_w+8,0,lid_thickness])rotate([180,0,0])
        intersection(){lid();translate([-max_w/2-1,clip_y-6,-clip_length-.1])cube([max_w+2,12,lid_thickness+clip_length+.2]);}
}
module pcb_envelope(){
    color([.04,.24,.16])translate([-pcb_width/2,board_y0,pcb_z])cube([pcb_width,pcb_length,pcb_thickness]);
    color([.7,.72,.75])translate([-10,board_y1-22,pcb_z+pcb_thickness])cube([20,16,2.7]);
    for(x=[-7,7])color([.72,.73,.78])translate([x-4,board_y0-1.5,pcb_z+pcb_thickness])cube([8,7,3.2]);
}
if(part=="base")base();
else if(part=="lid")translate([0,0,lid_thickness])rotate([180,0,0])lid();
else if(part=="fit_coupon")fit_coupon();
else if(part=="latch_coupon")latch_coupon();
else if(part=="plate"){
    translate([max_w+9,body_l/2+4,0]){
        translate([-(max_w+9)/2,0,0])base();
        translate([(max_w+9)/2,0,lid_thickness])rotate([180,0,0])lid();
    }
}
else if(part=="collision")intersection(){base();translate([0,0,body_h])lid();}
else if(part=="assembly"){color([.12,.16,.20])base();color([.18,.54,.54])translate([0,0,body_h])lid();}
else if(part=="exploded"){color([.12,.16,.20])base();pcb_envelope();color([.18,.54,.54])translate([0,0,body_h+18])lid();}
