// MiniBot 瓦力履带小车风（正面 15° 仰角）参数化外壳源码
// 可在 OpenSCAD 中打开微调任意参数后按 F6 渲染导出 STL
$fn = 64;

wall = 2.4;
inner_w = 82.0;   // 适配 78mm PCB
inner_l = 76.0;   // 适配 70mm PCB
outer_w = inner_w + 2*wall;
outer_l = inner_l + 2*wall;
chassis_h = 34.0;
top_h = 44.0;
tilt_deg = 15.0;

module chassis() {
    difference() {
        union() {
            // 外壳主体
            difference() {
                translate([-outer_w/2, -outer_l/2, 0]) cube([outer_w, outer_l, chassis_h]);
                translate([-inner_w/2, -inner_l/2, wall]) cube([inner_w, inner_l, chassis_h]);
            }
            // 4x PCB M3 支撑柱 (孔距 71x63mm, 高度 24mm)
            for (sx = [-35.5, 35.5], sy = [-31.5, 31.5])
                translate([sx, sy, wall]) cylinder(h=24-wall, r=3.4);
            // 双 N20 电机座 (12x10x24mm)
            for (side = [-1, 1]) {
                x0 = (side == -1) ? -inner_w/2 : inner_w/2 - 24.5;
                translate([x0, 2-8.5, wall]) cube([24.5, 17, 14]);
            }
        }
        // PCB M3 螺丝孔
        for (sx = [-35.5, 35.5], sy = [-31.5, 31.5])
            translate([sx, sy, wall]) cylinder(h=25, r=1.45);
        // N20 电机内槽与轴孔
        for (side = [-1, 1]) {
            x0 = (side == -1) ? -inner_w/2 : inner_w/2 - 24.5;
            translate([x0, 2-6.3, 5.8]) cube([24.5, 12.6, 12]);
        }
        translate([-outer_w/2-1, 2, 11]) rotate([0,90,0]) cylinder(h=outer_w+2, r=2.6);
        // 右侧 Type-C 充电口 & 电源开关
        translate([inner_w/2-1, -18, 25]) cube([wall+2, 13, 8]);
        translate([inner_w/2-1, 14, 25]) cube([wall+2, 10, 7]);
        // 左侧 ESP32 USB 调试口
        translate([-outer_w/2-1, 8, 25]) cube([wall+2, 24, 8]);
        // 底部 GS28 喇叭出音槽
        for (k = [-2:2])
            translate([-10.5, -21 + k*4.2 - 1.1, -1]) cube([21, 2.2, wall+2]);
    }
}

module top_shell() {
    dx = top_h * tan(tilt_deg);
    roof_cy = ((-outer_l/2 + dx) + outer_l/2) / 2;
    difference() {
        union() {
            // 主壳体（正面 15° 仰角）
            hull() {
                translate([-outer_w/2, -outer_l/2, 0]) cube([outer_w, outer_l, 0.1]);
                translate([-outer_w/2, -outer_l/2 + dx, top_h-0.1]) cube([outer_w, outer_l - dx, 0.1]);
            }
            // 瓦力风帽檐
            translate([-outer_w/2, -outer_l/2 + dx - 4, top_h - 2.4]) cube([outer_w, 4, 2.4]);
            // 顶部 Ø55.8mm ES7210 四麦灯环座
            translate([0, roof_cy, top_h]) difference() {
                cylinder(h=3.5, d=55.8 + 4.8);
                translate([0,0,-0.5]) cylinder(h=4.5, d=55.8);
            }
        }
        // 挖空内腔
        hull() {
            translate([-inner_w/2, -inner_l/2, -1]) cube([inner_w, inner_l, 0.1]);
            translate([-inner_w/2, -inner_l/2 + dx, top_h - wall]) cube([inner_w, inner_l - dx, 0.1]);
        }
        // 正面 OLED 视窗 (24.5x16mm)
        translate([-27.25, -outer_l/2 - 5, 13]) cube([24.5, 25, 16]);
        // 正面 OV2640 镜头孔 (Ø17mm)
        translate([17, -outer_l/2 + 6, 22]) rotate([90 - tilt_deg, 0, 0]) cylinder(h=25, d=17.0, center=true);
        // 顶部穿线孔
        translate([-9, roof_cy - 7, top_h - wall - 1]) cube([18, 14, wall + 2]);
    }
}

// 预览时取消下面注释即可单独渲染底盘或上盖：
chassis();
translate([0, 0, chassis_h + 6]) top_shell();
