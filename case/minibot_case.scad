// MiniBot 瓦力履带小车风（正面 15° 仰角）参数化外壳源码
// 可在 OpenSCAD 中打开微调任意参数后按 F6 渲染导出 STL
$fn = 64;

wall = 2.4;
inner_w = 82.0;   // 适配 78mm PCB
inner_l = 76.0;   // 适配 70mm PCB
outer_w = inner_w + 2*wall;
outer_l = inner_l + 2*wall;
chassis_h = 31.0;
top_h = 54.0;
tilt_deg = 15.0;

module chassis() {
    difference() {
        union() {
            // 外壳主体
            difference() {
                translate([-outer_w/2, -outer_l/2, 0]) cube([outer_w, outer_l, chassis_h]);
                translate([-inner_w/2, -inner_l/2, wall]) cube([inner_w, inner_l, chassis_h]);
            }
            // 4x PCB M3 支撑柱 (孔距 71x63mm, 高度 21mm)
            for (sx = [-35.5, 35.5], sy = [-31.5, 31.5])
                translate([sx, sy, wall]) cylinder(h=21-wall, r=3.4);
            // 双 N20 电机座 (12x10x24mm, 位于 Y=-9 适配前大后小履带)
            for (side = [-1, 1]) {
                x0 = (side == -1) ? -inner_w/2 : inner_w/2 - 24.5;
                translate([x0, -9-8.5, wall]) cube([24.5, 17, 14]);
            }
        }
        // PCB M3 螺丝孔
        for (sx = [-35.5, 35.5], sy = [-31.5, 31.5])
            translate([sx, sy, wall]) cylinder(h=25, r=1.45);
        // N20 电机内槽与大轮轴孔 (Y=-9, Z=11)
        for (side = [-1, 1]) {
            x0 = (side == -1) ? -inner_w/2 : inner_w/2 - 24.5;
            translate([x0, -9-6.3, 5.8]) cube([24.5, 12.6, 12]);
        }
        translate([-outer_w/2-1, -9, 11]) rotate([0,90,0]) cylinder(h=outer_w+2, r=2.6);
        // 小链轮 & 连杆 M3 固定孔 (Y=+21.41, Z=5.0, 与大轮中心距 31mm, 高差 6mm)
        translate([-outer_w/2-1, 21.41, 5.0]) rotate([0,90,0]) cylinder(h=outer_w+2, r=1.7);
        // 右侧 Type-C 充电口 (U型槽) & 横置电源开关槽 (13mm U型通槽 + 18mm×1.2mm 外侧指槽)
        translate([inner_w/2-1, -18, 22]) cube([wall+2, 13, chassis_h-21]);
        translate([inner_w/2-1, 12.5, 21.5]) cube([wall+2, 13, chassis_h-20.5]);
        translate([inner_w/2+wall/2, 10.0, 21.5]) cube([wall/2+1, 18, chassis_h-20.5]);
        // 左侧 ESP32 USB 调试口 (U型槽)
        translate([-outer_w/2-1, 8, 22]) cube([wall+2, 24, chassis_h-21]);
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
        // 正面上方居中 2.42 寸 OLED 视窗 (56.0x28.0mm, 中心 Z=37.0)
        translate([-28.0, -outer_l/2 - 5, 23.0]) cube([56.0, 25, 28.0]);
        // 下巴居中 OV2640 镜头孔 (Ø16.8mm, 中心 Z=11.6)
        translate([0, -outer_l/2 + 3.1, 11.6]) rotate([90 - tilt_deg, 0, 0]) cylinder(h=25, d=16.8, center=true);
        // 顶部穿线孔
        translate([-9, roof_cy - 7, top_h - wall - 1]) cube([18, 14, wall + 2]);
    }
}

module d_shaft_hole(h=10, d=3.3, flat=2.8) {
    intersection() {
        cylinder(h=h, d=d);
        translate([-d/2, -d/2, 0]) cube([flat, d, h]);
    }
}

module wheel_kit() {
    // 2x N20 D型轴 -> 大链轮 5 销转接卡盘
    for (cx = [-16, 16]) {
        translate([cx, 0, 0]) difference() {
            union() {
                cylinder(h=2.6, d=22.8);
                cylinder(h=7.6, d=5.6);
                for (k = [0:4])
                    rotate([0, 0, k*72]) translate([8.9, 0, 2.6]) cylinder(h=3.2, d=3.2);
            }
            translate([0, 0, -0.5]) d_shaft_hole(h=9, d=3.3, flat=2.8);
        }
    }
    // 2x 大轮内侧隔套垫圈 (厚 2.5mm)
    for (cx = [-16, 16]) {
        translate([cx, 24, 0]) difference() {
            cylinder(h=2.5, d=10.0);
            translate([0, 0, -0.5]) cylinder(h=3.5, d=6.4);
        }
    }
    // 2x 小轮 M3 滑动轴套 (法兰 2.5mm + Ø5.6x4.0mm 滑动轴颈)
    for (cx = [-16, 16]) {
        translate([cx, 40, 0]) difference() {
            union() {
                cylinder(h=2.5, d=10.0);
                cylinder(h=6.5, d=5.6);
            }
            translate([0, 0, -0.5]) cylinder(h=7.5, d=3.4);
        }
    }
    // 2.0x2.0mm 水口连杆框架（合成单一整体，打印后剪断）
    translate([-5.6, -1.0, 0]) cube([11.2, 2.0, 2.0]);
    translate([-11.8, 39.0, 0]) cube([23.6, 2.0, 2.0]);
    for (cx = [-16, 16]) {
        translate([cx - 1.0, 10.4, 0]) cube([2.0, 9.4, 2.0]);
        translate([cx - 1.0, 28.2, 0]) cube([2.0, 7.6, 2.0]);
    }
}

// 预览时取消下面注释即可单独渲染底盘、上盖或轮组转接件：
chassis();
translate([0, 0, chassis_h + 6]) top_shell();
// wheel_kit();
