// SummerLink removable bridge enclosure — original parametric prototype.
// Units: mm. Measure the exact, UNPOWERED board before selecting a profile.
// No electrical role, VBUS or USB host functionality is implied by fit.
part = "base"; // [base,lid,fit_coupon,plate,assembly,exploded]
pcb_length = 57; // Measure complete PCB/module envelope, excluding plugs.
pcb_width = 28;
pcb_thickness = 1.6;
under_clearance = 3.0; // Bare / unsoldered headers; increase for pin tails.
top_clearance = 5.5; // Measure highest component and top-side pins.
side_clearance = 0.45; // Per side; tune with fit coupon.
end_clearance = 1.0;
wall = 1.8;
base_floor = 2.0;
lid_thickness = 2.0;
lip_depth = 1.2;
lip_clearance = 0.30;
edge_overlap = 0.85;
usb_window_height = 8.0; // Measure plug housings, not just connector shells.
usb_window_extra = 2.5;
screw_clearance = 2.8; // M2.5 clearance, tune for printer.
pilot_diameter = 2.05; // M2.5 plastic-thread engagement, test scrap first.
boss_diameter = 5.1;
engrave_label = true;
edge_retainers = true; // Turn off for obstructed pad/header edges; provide safe retention.
front_stops = true; // Turn off only if connector geometry blocks these stops.
$fn=36;

// Four fasteners live in outboard channels, away from the PCB. The
// model never relies on soldered pins or undocumented PCB mounting holes.
side_channel = 5.2;
front_gap = 2.0;
rear_gap = 2.5;
body_w = pcb_width + 2*(side_clearance+side_channel+wall);
body_l = pcb_length + front_gap + rear_gap + 2*wall;
radius = 4.0;
board_y0 = -body_l/2 + wall + front_gap;
board_y1 = board_y0 + pcb_length;
pcb_z = base_floor + under_clearance;
body_h = max(pcb_z+pcb_thickness+top_clearance, pcb_z+usb_window_height-0.9);
boss_x = pcb_width/2 + side_clearance + boss_diameter/2 + 0.45;
boss_y0 = board_y0+6.0;
boss_y1 = board_y1-23.0; // rear antenna zone has no fastener
usb_w = min(body_w-2*(wall+1.2),pcb_width+usb_window_extra);
usb_z = max(base_floor,pcb_z-0.9);
support_y = [board_y0+6,board_y1-16];
guide_x = pcb_width/2+side_clearance;

assert(pcb_length>=48 && pcb_length<=80,"unsupported PCB length; recheck");
assert(pcb_width>=21 && pcb_width<=34,"unsupported PCB width; recheck");
assert(under_clearance>=2.5 && top_clearance>=3,"check all component and header clearances");
assert(boss_y1-boss_y0>=10,"board too short for fastener layout");
assert(usb_w>=pcb_width,"check connector and cable clearance");

module round_box(w,l,h,r) {
    hull() for (x=[-w/2+r,w/2-r],y=[-l/2+r,l/2-r])
        translate([x,y,0]) cylinder(r=r,h=h);
}
module usb_window() {
    // A broad, shared front opening accepts either dual-USB layout;
    // check BOTH cable plug envelopes in the unpowered trial fit.
    translate([-usb_w/2,-body_l/2-0.3,usb_z])
        cube([usb_w,wall+0.6,body_h-usb_z+0.4]);
}
module vent_slot(w,l,h) {
    hull() for (y=[-l/2+w/2,l/2-w/2])
        translate([0,y,0]) cylinder(d=w,h=h,$fn=24);
}
module supports() {
    // Narrow, discontinuous edge ledges: never bear against solder tails.
    for (side=[-1,1],y=support_y) {
        x0=side>0?pcb_width/2-edge_overlap:-(guide_x+side_channel+0.35);
        translate([x0,y-2.5,base_floor-0.02])
            cube([guide_x+side_channel-(pcb_width/2-edge_overlap)+0.35,5,under_clearance+0.02]);
        gx=side>0?guide_x:-guide_x-1.25;
        translate([gx,y-2.5,pcb_z-0.03])
            cube([1.25,5,pcb_thickness+0.65]);
    }
    // Front corner stops resist cable unplugging without occupying the
    // broad connector aperture above the substrate. Review actual
    // connector positions on the unpowered board.
    if(front_stops) for(side=[-1,1])
        translate([side*(pcb_width/2-0.7)-0.9,board_y0-end_clearance-0.6,base_floor-0.02])
            cube([1.8,0.6,under_clearance+pcb_thickness+0.12]);
    // Rear stops contact the substrate edge only; no metal in the
    // antenna area. The design is not a calibrated RF enclosure.
    for(side=[-1,1])
        translate([side*(pcb_width/2-1.7)-1.4,board_y1+end_clearance,base_floor-0.02])
            cube([2.8,1.2,under_clearance+pcb_thickness+0.32]);
}
module base() {
    difference(){
        union(){
            difference(){
                round_box(body_w,body_l,body_h,radius);
                translate([0,0,base_floor])
                    round_box(body_w-2*wall,body_l-2*wall,body_h+0.2,radius-wall);
            }
            supports();
            for(x=[-boss_x,boss_x],y=[boss_y0,boss_y1]) {
                translate([x,y,base_floor-0.02])
                    cylinder(d=boss_diameter,h=body_h-base_floor+0.02);
                // Web to the outside wall for screw-load resistance.
                translate([x>0?x:x-boss_diameter/2-1.2,y-1.3,base_floor-0.02])
                    cube([boss_diameter/2+1.2,2.6,body_h-base_floor+0.02]);
            }
        }
        usb_window();
        for(x=[-boss_x,boss_x],y=[boss_y0,boss_y1])
            translate([x,y,max(base_floor,body_h-6.3)])
                cylinder(d=pilot_diameter,h=6.5);
        // Side ventilation below the cover, outside the screw positions.
        for(side=[-1,1],y=[board_y1-13,board_y1-8,board_y1-3])
            translate([side*(body_w/2)-wall*1.5,y,pcb_z+pcb_thickness+1.0])
                rotate([0,90,0]) vent_slot(1.8,4,wall*3);
    }
}
module lid() {
    // Print with the flat top on the bed: explicit transform below.
    difference(){
        union(){
            round_box(body_w,body_l,lid_thickness,radius);
            // No preload: the lid limits lift at bare, verified board
            // edges with 0.35 mm clearance. Taller header boards may need
            // retainers disabled or bespoke geometry.
            if(edge_retainers) for(side=[-1,1],y=support_y) {
                h=body_h-pcb_z-pcb_thickness-0.35;
                width=edge_overlap+0.15;
                translate([side>0?pcb_width/2-edge_overlap:-pcb_width/2-0.15,y-2.4,-h])
                    cube([width,4.8,h+0.05]);
            }
            translate([0,0,-lip_depth]) difference(){
                round_box(body_w-2*(wall+lip_clearance),body_l-2*(wall+lip_clearance),lip_depth+0.03,max(1,radius-wall-lip_clearance));
                translate([0,0,-0.05]) round_box(body_w-2*(wall+lip_clearance+0.65),body_l-2*(wall+lip_clearance+0.65),lip_depth+0.2,max(0.6,radius-wall-lip_clearance-0.65));
            }
        }
        // Front lip is omitted across the plug window. Cut out around
        // bosses so that the lid cannot bind on the screw columns.
        translate([-usb_w/2,-body_l/2-0.2,-lip_depth-0.1])
            cube([usb_w,wall+front_gap+0.5,lip_depth+0.13]);
        for(x=[-boss_x,boss_x],y=[boss_y0,boss_y1]){
            translate([x,y,-lip_depth-0.1])
                cylinder(d=screw_clearance,h=lid_thickness+lip_depth+0.3);
            translate([x,y,-lip_depth-0.02])
                cylinder(d=boss_diameter+0.7,h=lip_depth+0.03);
        }
        // Ventilation above the module, without metal mesh or conductive filament.
        for(x=[-10,-5,0,5,10])
            translate([x,board_y1-9,-0.2]) vent_slot(2.0,11,lid_thickness+0.4);
        // Engraved wordmark; visual only. No shallow unsupported protrusions.
        if(engrave_label) translate([0,board_y0+16,lid_thickness-0.48])
            linear_extrude(height=0.6) text("SUMMERLINK",size=3.6,halign="center",valign="center",font="Liberation Sans:style=Bold");
    }
}
module fit_coupon() {
    // 9 mm strip with the same rail fit and one pilot bore; verify with
    // the exact unpowered PCB or a measured nonconductive surrogate.
    intersection(){
        base();
        translate([-body_w/2-1,boss_y0-4,-0.1])
            cube([body_w+2,8,body_h+0.2]);
    }
}
module dummy_pcb() {
    // Mechanical envelope only, not a board schematic or actual component location.
    color([0.04,0.24,0.16]) translate([-pcb_width/2,board_y0,pcb_z])
        cube([pcb_width,pcb_length,pcb_thickness]);
    color([0.7,0.72,0.76]) translate([-10,board_y1-22,pcb_z+pcb_thickness])
        cube([20,16,2.7]);
    for(x=[-7,7]) color([0.72,0.73,0.78]) translate([x-4,board_y0-1.5,pcb_z+pcb_thickness])
        cube([8,7,3.2]);
}
if(part=="base") base();
else if(part=="lid") translate([0,0,lid_thickness]) rotate([180,0,0]) lid();
else if(part=="fit_coupon") fit_coupon();
else if(part=="plate"){
    translate([body_w+8,body_l/2+4,0]){
        translate([-(body_w+8)/2,0,0]) base();
        translate([(body_w+8)/2,0,lid_thickness]) rotate([180,0,0]) lid();
    }
}
else if(part=="assembly"){
    color([0.12,0.16,0.20]) base();
    color([0.18,0.54,0.54]) translate([0,0,body_h]) lid();
}
else if(part=="collision") intersection(){base();translate([0,0,body_h]) lid();}
else if(part=="exploded"){
    color([0.12,0.16,0.20]) base();
    dummy_pcb();
    color([0.18,0.54,0.54]) translate([0,0,body_h+18]) lid();
}
