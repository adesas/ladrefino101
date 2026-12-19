// Parametric 3D-Printable Enclosure — 2018 Kia Niro PHEV DIY SMDPS (Tiva C + HW-688 + 2x SN65HVD230)
// Print in ASA or ABS (never PLA — under-dash summer temps reach 70C+). Zero supports needed!
// Measured assembly: ~3.9" (99mm) W x ~4.6" (117mm) L x ~2.0" (51mm) H

$fn = 48;

// Select part to render: "both", "base", or "lid"
part = "both";

// Internal cavity dimensions (mm)
inner_x = 105.0;
inner_y = 122.0;
inner_z = 54.0;

wall      = 2.8;
floor_t   = 2.8;
lid_t     = 2.8;
corner_r  = 4.0;

outer_x   = inner_x + 2 * wall;
outer_y   = inner_y + 2 * wall;
base_h    = floor_t + inner_z;

// M3 corner bosses
boss_d        = 8.8;
screw_pilot_d = 2.8;  // M3 self-tap or press M3 heat-set insert
screw_clr_d   = 3.4;
screw_cbore_d = 6.4;
screw_cbore_h = 1.6;
screw_depth   = 16.0;
boss_off_x    = inner_x / 2 - boss_d / 2 + 0.6;
boss_off_y    = inner_y / 2 - boss_d / 2 + 0.6;

// Open-top U-shaped wire exit cutout on -X wall (no need to unplug 4-pin connectors!)
cutout_w     = 30.0;
cutout_depth = 24.0;
cutout_r     = 5.0;
tongue_drop  = 10.0;  // Leaves 30 x 14 mm smooth wire exit tunnel when lid is closed

// Lid alignment lip
lip_clr = 0.35;
lip_w   = 1.6;
lip_h   = 2.6;

// Exterior zip-tie / M4 mounting ears
ear_ext   = 12.0;
ear_w     = 18.0;
ear_h     = 4.5;
ear_y_off = 38.0;

module rbox(w, d, h, r) {
  linear_extrude(height = h)
    offset(r = r)
      square([w - 2 * r, d - 2 * r], center = true);
}

module smdps_base() {
  difference() {
    union() {
      // Hollow box shell
      difference() {
        rbox(outer_x, outer_y, base_h, corner_r);
        translate([0, 0, floor_t])
          rbox(inner_x, inner_y, inner_z + 2, max(1.2, corner_r - wall));
      }
      // 4 interior corner screw bosses tied cleanly into walls
      intersection() {
        rbox(outer_x, outer_y, base_h, corner_r);
        for (sx = [-1, 1], sy = [-1, 1]) {
          bx = sx * boss_off_x;
          by = sy * boss_off_y;
          translate([bx, by, floor_t]) cylinder(d = boss_d, h = inner_z);
          translate([bx + sx * (boss_d / 4), by, floor_t + inner_z / 2])
            cube([boss_d / 2 + wall, boss_d, inner_z], center = true);
          translate([bx, by + sy * (boss_d / 4), floor_t + inner_z / 2])
            cube([boss_d, boss_d / 2 + wall, inner_z], center = true);
        }
      }
      // 4 exterior zip-tie / M4 mounting ears
      for (sx = [-1, 1], sy = [-1, 1]) {
        difference() {
          translate([sx * (outer_x / 2 + ear_ext / 2 - 2), sy * ear_y_off, 0])
            rbox(ear_ext + 4, ear_w, ear_h, 3.0);
          translate([sx * (outer_x / 2 + ear_ext / 2 + 0.5), sy * ear_y_off, -1])
            rbox(5.5, 8.0, ear_h + 2, 1.5);
        }
      }
    }
    // 4 M3 pilot holes
    for (sx = [-1, 1], sy = [-1, 1])
      translate([sx * boss_off_x, sy * boss_off_y, base_h - screw_depth])
        cylinder(d = screw_pilot_d, h = screw_depth + 1);

    // Open-top U-shaped wire exit cutout on -X wall
    translate([-outer_x / 2, 0, base_h - cutout_depth + cutout_r]) {
      hull() {
        for (sy = [-1, 1]) {
          translate([0, sy * (cutout_w / 2 - cutout_r), 0])
            rotate([0, 90, 0]) cylinder(r = cutout_r, h = wall + 6, center = true);
          translate([0, sy * (cutout_w / 2 - cutout_r), cutout_depth + 4])
            rotate([0, 90, 0]) cylinder(r = cutout_r, h = wall + 6, center = true);
        }
      }
    }

    // Internal floor zip-tie strain-relief slots right inside the wire cutout
    for (sy = [-1, 1])
      translate([-inner_x / 2 + 10, sy * 11, -1])
        rbox(6.0, 3.2, floor_t + 2, 1.0);
  }
}

module smdps_lid() {
  // Oriented face-down (Z = 0 is top exterior face) for zero-support printing
  difference() {
    union() {
      rbox(outer_x, outer_y, lid_t, corner_r);
      // Alignment lip
      difference() {
        translate([0, 0, lid_t])
          rbox(inner_x - 2 * lip_clr, inner_y - 2 * lip_clr, lip_h, max(1.0, corner_r - wall - lip_clr));
        translate([0, 0, lid_t - 1])
          rbox(inner_x - 2 * (lip_clr + lip_w), inner_y - 2 * (lip_clr + lip_w), lip_h + 2, 0.8);
        for (sx = [-1, 1], sy = [-1, 1])
          translate([sx * boss_off_x, sy * boss_off_y, lid_t - 0.5])
            cylinder(d = boss_d + 1.8, h = lip_h + 2);
        translate([-outer_x / 2, 0, lid_t + lip_h / 2])
          cube([wall + 10, cutout_w + 2, lip_h + 2], center = true);
      }
      // Clamping tongue for wire cutout
      translate([-outer_x / 2 + wall / 2, 0, lid_t])
        rbox(wall, cutout_w - 0.8, tongue_drop, 1.0);
    }
    // 4 M3 clearance + counterbore holes
    for (sx = [-1, 1], sy = [-1, 1]) {
      translate([sx * boss_off_x, sy * boss_off_y, -1])
        cylinder(d = screw_clr_d, h = lid_t + lip_h + 4);
      translate([sx * boss_off_x, sy * boss_off_y, -0.5])
        cylinder(d = screw_cbore_d, h = screw_cbore_h + 0.5);
    }
    // 5 LED viewing & buck cooling slots
    for (i = [-2 : 2])
      translate([0, i * 11, -1])
        rbox(26.0, 2.8, lid_t + 2, 1.39);
  }
}

if (part == "base") {
  smdps_base();
} else if (part == "lid") {
  smdps_lid();
} else {
  smdps_base();
  translate([outer_x + 28, 0, 0]) smdps_lid();
}
