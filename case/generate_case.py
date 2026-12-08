#!/usr/bin/env python3
"""
MiniBot 瓦力履带小车风（正面 15° 仰角）3D 打印外壳生成器
零外部依赖，直接生成：
  - minibot_chassis.stl    下底盘（双 N20 电机座 + 18650 电池仓 + GS28 3W 喇叭位 + PCB M3 柱 + 侧边接口）
  - minibot_top_shell.stl  上盖（15° 仰角正面：OLED 视窗 + OV2640 镜头孔；顶部 Ø55mm ES7210 四麦灯环座）
  - minibot_case.scad      同参数 OpenSCAD 源码（方便后续微调）
  - preview_case.svg       三视图 + 装配尺寸示意图
"""
import math
import os
import struct

HERE = os.path.dirname(os.path.abspath(__file__))

# ==================== 核心机械参数 (mm) ====================
WALL = 2.4
TOL  = 0.4

# 内腔尺寸（适配 78x70mm PCB）
INNER_W = 82.0   # X: -41 .. +41
INNER_L = 76.0   # Y: -38 .. +38 (Y负=前, Y正=后)
OUTER_W = INNER_W + 2 * WALL  # 86.8
OUTER_L = INNER_L + 2 * WALL  # 80.8

CHASSIS_H = 34.0  # 下底盘总高
TOP_H     = 44.0  # 上盖高度
TILT_DEG  = 15.0  # 正面仰角

# PCB M3 孔距
PCB_HOLE_X = 71.0 / 2.0  # 35.5
PCB_HOLE_Y = 63.0 / 2.0  # 31.5
PCB_Z      = 24.0        # PCB 底面高度

# N20 电机 (12x10x24 + 10mm 轴)
N20_Y = 2.0
N20_Z = 11.0

# 18650 电池 (Ø18x65)
BAT_Y = 23.0

# GS28 4Ω 3W 喇叭 (27.5x27.5x13, 孔距23)
SPK_Y = -21.0

# 顶部 ES7210 四麦板 (Ø55)
MIC_DIA = 55.8


# ==================== 纯 Python 三角网格工具 ====================
class Mesh:
    def __init__(self):
        self.tris = []  # list of ((x1,y1,z1), (x2,y2,z2), (x3,y3,z3))

    def add_tri(self, a, b, c):
        self.tris.append((a, b, c))

    def add_quad(self, a, b, c, d):
        self.tris.append((a, b, c))
        self.tris.append((a, c, d))

    def add_box(self, x0, y0, z0, x1, y1, z1):
        if x1 <= x0 or y1 <= y0 or z1 <= z0:
            return
        p000 = (x0, y0, z0); p100 = (x1, y0, z0)
        p110 = (x1, y1, z0); p010 = (x0, y1, z0)
        p001 = (x0, y0, z1); p101 = (x1, y0, z1)
        p111 = (x1, y1, z1); p011 = (x0, y1, z1)
        # Bottom (-Z)
        self.add_quad(p000, p010, p110, p100)
        # Top (+Z)
        self.add_quad(p001, p101, p111, p011)
        # Front (-Y)
        self.add_quad(p000, p100, p101, p001)
        # Back (+Y)
        self.add_quad(p110, p010, p011, p111)
        # Left (-X)
        self.add_quad(p010, p000, p001, p011)
        # Right (+X)
        self.add_quad(p100, p110, p111, p101)

    def add_prism_8(self, b0, b1, b2, b3, t0, t1, t2, t3):
        """通用六面体（底面 b0..b3 逆时针从上往下看，顶面 t0..t3 对应）"""
        self.add_quad(b0, b3, b2, b1)  # bottom
        self.add_quad(t0, t1, t2, t3)  # top
        self.add_quad(b0, b1, t1, t0)  # side 0-1
        self.add_quad(b1, b2, t2, t1)  # side 1-2
        self.add_quad(b2, b3, t3, t2)  # side 2-3
        self.add_quad(b3, b0, t0, t3)  # side 3-0

    def add_ring_z(self, cx, cy, z0, z1, r_in, r_out, segs=48):
        """沿 Z 轴的空心圆柱/环（外径 r_out，内径 r_in）"""
        for i in range(segs):
            a0 = 2.0 * math.pi * i / segs
            a1 = 2.0 * math.pi * (i + 1) / segs
            c0, s0 = math.cos(a0), math.sin(a0)
            c1, s1 = math.cos(a1), math.sin(a1)
            ob0 = (cx + r_out * c0, cy + r_out * s0, z0)
            ob1 = (cx + r_out * c1, cy + r_out * s1, z0)
            ot0 = (cx + r_out * c0, cy + r_out * s0, z1)
            ot1 = (cx + r_out * c1, cy + r_out * s1, z1)
            ib0 = (cx + r_in * c0, cy + r_in * s0, z0)
            ib1 = (cx + r_in * c1, cy + r_in * s1, z0)
            it0 = (cx + r_in * c0, cy + r_in * s0, z1)
            it1 = (cx + r_in * c1, cy + r_in * s1, z1)
            self.add_quad(ob0, ob1, ot1, ot0)  # outer
            self.add_quad(ib1, ib0, it0, it1)  # inner
            self.add_quad(it0, ot0, ot1, it1)  # top
            self.add_quad(ob0, ib0, ib1, ob1)  # bottom

    def add_wall_with_cutouts_x(self, x0, x1, y_min, y_max, z_min, z_max, cutouts):
        """
        沿 X 方向有一定厚度 (x0..x1) 的侧墙，在 (y, z) 平面上挖出矩形开孔。
        cutouts: list of (cy0, cy1, cz0, cz1)
        """
        ys = sorted(set([y_min, y_max] + [v for c in cutouts for v in (c[0], c[1]) if y_min < v < y_max]))
        zs = sorted(set([z_min, z_max] + [v for c in cutouts for v in (c[2], c[3]) if z_min < v < z_max]))
        for iy in range(len(ys) - 1):
            ya, yb = ys[iy], ys[iy + 1]
            ym = 0.5 * (ya + yb)
            for iz in range(len(zs) - 1):
                za, zb = zs[iz], zs[iz + 1]
                zm = 0.5 * (za + zb)
                in_cut = any(c[0] <= ym <= c[1] and c[2] <= zm <= c[3] for c in cutouts)
                if not in_cut:
                    self.add_box(x0, ya, za, x1, yb, zb)

    def add_plate_with_cutouts_z(self, z0, z1, x_min, x_max, y_min, y_max, cutouts):
        """在水平板 (z0..z1) 上挖出矩形开孔 cutouts: list of (cx0, cx1, cy0, cy1)"""
        xs = sorted(set([x_min, x_max] + [v for c in cutouts for v in (c[0], c[1]) if x_min < v < x_max]))
        ys = sorted(set([y_min, y_max] + [v for c in cutouts for v in (c[2], c[3]) if y_min < v < y_max]))
        for ix in range(len(xs) - 1):
            xa, xb = xs[ix], xs[ix + 1]
            xm = 0.5 * (xa + xb)
            for iy in range(len(ys) - 1):
                ya, yb = ys[iy], ys[iy + 1]
                ym = 0.5 * (ya + yb)
                in_cut = any(c[0] <= xm <= c[1] and c[2] <= ym <= c[3] for c in cutouts)
                if not in_cut:
                    self.add_box(xa, ya, z0, xb, yb, z1)

    def save_stl(self, path):
        with open(path, "wb") as f:
            header = b"MiniBot Wall-E 15deg Case - Generated by Antigravity".ljust(80, b"\0")[:80]
            f.write(header)
            f.write(struct.pack("<I", len(self.tris)))
            for a, b, c in self.tris:
                ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
                vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
                nx = uy * vz - uz * vy
                ny = uz * vx - ux * vz
                nz = ux * vy - uy * vx
                ln = math.sqrt(nx * nx + ny * ny + nz * nz)
                if ln > 1e-12:
                    nx /= ln; ny /= ln; nz /= ln
                else:
                    nx, ny, nz = 0.0, 0.0, 1.0
                f.write(struct.pack("<12fH", nx, ny, nz,
                                    a[0], a[1], a[2],
                                    b[0], b[1], b[2],
                                    c[0], c[1], c[2], 0))

    def bbox(self):
        xs = [p[0] for t in self.tris for p in t]
        ys = [p[1] for t in self.tris for p in t]
        zs = [p[2] for t in self.tris for p in t]
        return (min(xs), max(xs), min(ys), max(ys), min(zs), max(zs))


# ==================== Part 1: 下底盘 ====================
def build_chassis():
    m = Mesh()
    ox, oy = OUTER_W / 2.0, OUTER_L / 2.0
    ix, iy = INNER_W / 2.0, INNER_L / 2.0

    # 1. 底板 (带 GS28 喇叭出音格栅槽，位于 Y = -21mm 附近)
    grille_cuts = []
    for k in range(-2, 3):
        gy = SPK_Y + k * 4.2
        grille_cuts.append((-10.5, 10.5, gy - 1.1, gy + 1.1))
    m.add_plate_with_cutouts_z(0.0, WALL, -ox, ox, -oy, oy, grille_cuts)

    # 2. 前墙 (-Y) 和 后墙 (+Y)
    m.add_box(-ox, -oy, WALL, ox, -iy, CHASSIS_H)
    m.add_box(-ox, iy, WALL, ox, oy, CHASSIS_H)

    # 3. 左墙 (-X): 留 N20 左电机轴孔 (5x5方孔, 中心 Y=2, Z=11) + ESP32 USB 调试口 (Y=8..32, Z=25..33)
    left_cuts = [
        (N20_Y - 2.6, N20_Y + 2.6, N20_Z - 2.6, N20_Z + 2.6),
        (8.0, 32.0, 25.0, 33.0),
    ]
    m.add_wall_with_cutouts_x(-ox, -ix, -iy, iy, WALL, CHASSIS_H, left_cuts)

    # 4. 右墙 (+X): 留 N20 右电机轴孔 + Type-C 充电口 (Y=-18..-5, Z=25..33) + 电源开关槽 (Y=14..24, Z=25..32)
    right_cuts = [
        (N20_Y - 2.6, N20_Y + 2.6, N20_Z - 2.6, N20_Z + 2.6),
        (-18.0, -5.0, 25.0, 33.0),
        (14.0, 24.0, 25.0, 32.0),
    ]
    m.add_wall_with_cutouts_x(ix, ox, -iy, iy, WALL, CHASSIS_H, right_cuts)

    # 5. 双 N20 电机固定卡槽 (机身 12x10x24mm，左右对称)
    # 槽内宽 12.6mm (Y: N20_Y-6.3 .. N20_Y+6.3), 底托高 Z=2.4..5.7, 侧挡板高 Z=2.4..16.5
    for side in (-1, 1):
        mx0 = -ix if side == -1 else ix - 24.5
        mx1 = -ix + 24.5 if side == -1 else ix
        # 电机底托垫块（让电机中心在 Z=11）
        m.add_box(mx0, N20_Y - 6.3, WALL, mx1, N20_Y + 6.3, N20_Z - 5.2)
        # 前后限位壁
        m.add_box(mx0, N20_Y - 8.5, WALL, mx1, N20_Y - 6.3, N20_Z + 5.5)
        m.add_box(mx0, N20_Y + 6.3, WALL, mx1, N20_Y + 8.5, N20_Z + 5.5)
        # 内侧尾挡板
        end_x0 = mx1 if side == -1 else mx0 - 2.2
        end_x1 = mx1 + 2.2 if side == -1 else mx0
        m.add_box(end_x0, N20_Y - 8.5, WALL, end_x1, N20_Y + 8.5, N20_Z + 5.5)

    # 6. 18650 电池仓限位挡板 (Ø18.6x66mm 横放于 Y=23mm)
    m.add_box(-33.5, BAT_Y - 11.5, WALL, 33.5, BAT_Y - 9.3, 14.0)
    m.add_box(-33.5, BAT_Y + 9.3, WALL, 33.5, BAT_Y + 11.5, 14.0)
    m.add_box(-35.7, BAT_Y - 11.5, WALL, -33.5, BAT_Y + 11.5, 14.0)
    m.add_box(33.5, BAT_Y - 11.5, WALL, 35.7, BAT_Y + 11.5, 14.0)

    # 7. GS28 4Ω 3W 喇叭固定框 (28.0x28.0x13mm, 位于前下部 Y=-21mm)
    m.add_box(-16.2, SPK_Y - 14.2, WALL, -14.0, SPK_Y + 14.2, 13.0)
    m.add_box(14.0, SPK_Y - 14.2, WALL, 16.2, SPK_Y + 14.2, 13.0)
    m.add_box(-16.2, SPK_Y + 14.0, WALL, 16.2, SPK_Y + 16.2, 13.0)

    # 8. 4 颗 PCB M3 支撑柱 (孔距 71x63mm, 顶面 Z=24.0mm)
    for sx in (-PCB_HOLE_X, PCB_HOLE_X):
        for sy in (-PCB_HOLE_Y, PCB_HOLE_Y):
            m.add_ring_z(sx, sy, WALL, PCB_Z, 1.45, 3.4, segs=24)

    # 9. 四角合盖定位止口/螺丝耳 (Z=28..34mm)
    for sx in (-ix + 3.5, ix - 3.5):
        for sy in (-iy + 3.5, iy - 3.5):
            m.add_ring_z(sx, sy, CHASSIS_H - 7.0, CHASSIS_H, 1.45, 3.5, segs=20)

    return m


# ==================== Part 2: 瓦力风 15° 仰角上盖 ====================
def build_top_shell():
    m = Mesh()
    ox, oy = OUTER_W / 2.0, OUTER_L / 2.0
    ix, iy = INNER_W / 2.0, INNER_L / 2.0
    H = TOP_H
    dx_tilt = H * math.tan(math.radians(TILT_DEG))  # 44 * tan(15°) ≈ 11.79mm

    # 顶部前后边界（正面 -Y 向后收 11.79mm，形成 15° 仰角脸）
    top_oy_front = -oy + dx_tilt
    top_iy_front = -iy + dx_tilt

    # 1. 后墙 (+Y 垂直)
    m.add_box(-ox, iy, 0.0, ox, oy, H)

    # 2. 左右梯形侧墙（前边向后倾 15°）
    for side in (-1, 1):
        xa = -ox if side == -1 else ix
        xb = -ix if side == -1 else ox
        # 底面 (-oy .. iy) 到顶面 (top_oy_front .. iy)
        m.add_prism_8(
            (xa, -oy, 0.0), (xb, -oy, 0.0), (xb, iy, 0.0), (xa, iy, 0.0),
            (xa, top_oy_front, H), (xb, top_oy_front, H), (xb, iy, H), (xa, iy, H)
        )

    # 3. 15° 仰角正面脸（带 OLED 视窗 + OV2640 Ø17mm 镜头方框开口）
    # 参数化 (x, s) 其中 s ∈ [0, H] 沿高度，y_outer(s) = -oy + s*tan(15°), y_inner(s) = y_outer(s) + WALL/cos(15°)
    tan_t = math.tan(math.radians(TILT_DEG))
    y_thick = WALL / math.cos(math.radians(TILT_DEG))

    # 开孔列表: (x0, x1, z0, z1)
    # 左侧 OLED 26x25 (可见视窗 24.5x16mm, 居中于 X=-15, Z=21)
    # 右侧 OV2640 镜头 (Ø17mm 方形/八角开孔 17.4x17.4mm, 居中于 X=+17, Z=22)
    front_cuts = [
        (-27.25, -2.75, 13.0, 29.0),   # OLED 视窗
        (8.3, 25.7, 13.3, 30.7),       # OV2640 镜头孔 (17.4x17.4mm)
    ]
    xs = sorted(set([-ix, ix] + [v for c in front_cuts for v in (c[0], c[1])]))
    zs = sorted(set([0.0, H] + [v for c in front_cuts for v in (c[2], c[3])]))
    for i in range(len(xs) - 1):
        xa, xb = xs[i], xs[i + 1]
        xm = 0.5 * (xa + xb)
        for j in range(len(zs) - 1):
            za, zb = zs[j], zs[j + 1]
            zm = 0.5 * (za + zb)
            if any(c[0] <= xm <= c[1] and c[2] <= zm <= c[3] for c in front_cuts):
                continue
            yoa = -oy + za * tan_t; yia = yoa + y_thick
            yob = -oy + zb * tan_t; yib = yob + y_thick
            m.add_prism_8(
                (xa, yoa, za), (xb, yoa, za), (xb, yia, za), (xa, yia, za),
                (xa, yob, zb), (xb, yob, zb), (xb, yib, zb), (xa, yib, zb)
            )

    # 瓦力风正面装饰帽檐（顶部向前伸出 4mm 遮阳檐）
    m.add_box(-ox, top_oy_front - 4.0, H - 2.4, ox, top_oy_front, H)

    # 4. 顶板 (Z = H-WALL .. H)，中心留 18x14mm 穿线孔给 ES7210 排线
    roof_cy = 0.5 * (top_oy_front + oy)
    wire_cuts = [(-9.0, 9.0, roof_cy - 7.0, roof_cy + 7.0)]
    m.add_plate_with_cutouts_z(H - WALL, H, -ox, ox, top_oy_front, oy, wire_cuts)

    # 5. 顶部 ES7210 四麦灯环固定座（Ø55.8mm 圆形围框，高 3.5mm，完全不遮挡麦克风和 24 颗灯）
    m.add_ring_z(0.0, roof_cy, H, H + 3.5, MIC_DIA / 2.0, MIC_DIA / 2.0 + 2.4, segs=64)

    # 6. 下沿合盖止口唇边（插入下底盘内腔 2.5mm，防止错位）
    m.add_box(-ix + 0.4, iy - 2.0, -2.5, ix - 0.4, iy - 0.4, 0.0)
    m.add_box(-ix + 0.4, -iy + 0.4, -2.5, -ix + 2.0, iy - 0.4, 0.0)
    m.add_box(ix - 2.0, -iy + 0.4, -2.5, ix - 0.4, iy - 0.4, 0.0)

    return m


# ==================== 同参数 OpenSCAD 源码 ====================
SCAD_SRC = """// MiniBot 瓦力履带小车风（正面 15° 仰角）参数化外壳源码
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
"""


# ==================== 生成三视图 SVG 预览 ====================
def save_preview_svg(path):
    svg = f"""<svg xmlns="http://www.w3.org/2000/svg" width="960" height="460" viewBox="0 0 960 460" style="background:#141820;font-family:sans-serif">
  <text x="24" y="34" fill="#e6edf3" font-size="18" font-weight="bold">MiniBot 瓦力履带小车外壳（正面 15° 仰角 · 双件分体打印）</text>
  <text x="24" y="56" fill="#8b949e" font-size="12">整机主体 86.8×80.8×78mm | 适配 78×70mm 主板 + 双 N20 + 18650 + GS28 3W 喇叭 + OLED + OV2640 + Ø55 四麦灯环</text>

  <!-- 1. 正视图 (Front View) -->
  <g transform="translate(60, 100)">
    <text x="108" y="-12" fill="#58a6ff" font-size="13" text-anchor="middle">正视图 (Front)</text>
    <!-- 左右履带轮子 (35mm宽) -->
    <rect x="-55" y="165" width="50" height="105" rx="8" fill="#21262d" stroke="#8b949e" stroke-width="2"/>
    <rect x="222" y="165" width="50" height="105" rx="8" fill="#21262d" stroke="#8b949e" stroke-width="2"/>
    <text x="-30" y="222" fill="#8b949e" font-size="10" text-anchor="middle">履带轮</text>
    <text x="247" y="222" fill="#8b949e" font-size="10" text-anchor="middle">履带轮</text>
    <!-- 顶部四麦灯环座 -->
    <rect x="38" y="22" width="141" height="10" rx="3" fill="#1f6feb" stroke="#58a6ff" stroke-width="1.5"/>
    <text x="108" y="16" fill="#79c0ff" font-size="10" text-anchor="middle">ES7210 Ø55 灯环</text>
    <!-- 上盖 -->
    <rect x="0" y="32" width="217" height="110" rx="6" fill="#2d333b" stroke="#adbac7" stroke-width="2"/>
    <!-- 瓦力帽檐 -->
    <rect x="-2" y="32" width="221" height="8" rx="2" fill="#444c56" stroke="#adbac7" stroke-width="1.2"/>
    <!-- OLED 视窗 -->
    <rect x="34" y="65" width="62" height="40" rx="3" fill="#0d1117" stroke="#58a6ff" stroke-width="2"/>
    <circle cx="53" cy="85" r="7" fill="#58a6ff"/><circle cx="77" cy="85" r="7" fill="#58a6ff"/>
    <text x="65" y="118" fill="#8b949e" font-size="10" text-anchor="middle">OLED 26×25</text>
    <!-- OV2640 镜头 -->
    <circle cx="151" cy="85" r="22" fill="#0d1117" stroke="#f0883e" stroke-width="2.5"/>
    <circle cx="151" cy="85" r="11" fill="#1f242c" stroke="#f0883e" stroke-width="1.5"/>
    <text x="151" y="118" fill="#8b949e" font-size="10" text-anchor="middle">OV2640 Ø16</text>
    <!-- 下底盘 -->
    <rect x="0" y="142" width="217" height="85" rx="4" fill="#22272e" stroke="#768390" stroke-width="2"/>
    <text x="108" y="188" fill="#8b949e" font-size="11" text-anchor="middle">下底盘 (34mm高)</text>
    <text x="108" y="205" fill="#6e7681" font-size="10" text-anchor="middle">内含 双N20 + 18650 + GS28喇叭</text>
    <text x="108" y="250" fill="#e6edf3" font-size="11" text-anchor="middle">机身宽 86.8mm</text>
  </g>

  <!-- 2. 侧视图 (Right Side View, 显示 15° 仰角 & 右侧接口) -->
  <g transform="translate(410, 100)">
    <text x="100" y="-12" fill="#58a6ff" font-size="13" text-anchor="middle">右侧视图 (15° 仰角 &amp; 充电/开关口)</text>
    <!-- 顶部四麦 -->
    <rect x="48" y="22" width="138" height="10" rx="3" fill="#1f6feb" stroke="#58a6ff" stroke-width="1.5"/>
    <!-- 15° 倾斜上盖 -->
    <polygon points="0,142 30,32 202,32 202,142" fill="#2d333b" stroke="#adbac7" stroke-width="2"/>
    <!-- 帽檐 -->
    <rect x="20" y="32" width="12" height="7" fill="#444c56" stroke="#adbac7" stroke-width="1.2"/>
    <text x="6" y="82" fill="#f0883e" font-size="11">15°仰角</text>
    <!-- 下底盘 -->
    <rect x="0" y="142" width="202" height="85" rx="4" fill="#22272e" stroke="#768390" stroke-width="2"/>
    <!-- Type-C 充电口 & 电源开关 -->
    <rect x="55" y="148" width="32" height="18" rx="3" fill="#0d1117" stroke="#3fb950" stroke-width="1.8"/>
    <text x="71" y="178" fill="#3fb950" font-size="9" text-anchor="middle">Type-C充电</text>
    <rect x="135" y="150" width="25" height="15" rx="2" fill="#0d1117" stroke="#d29922" stroke-width="1.8"/>
    <text x="147" y="178" fill="#d29922" font-size="9" text-anchor="middle">电源开关</text>
    <!-- N20 轴孔 -->
    <circle cx="106" cy="200" r="8" fill="#0d1117" stroke="#58a6ff" stroke-width="2"/>
    <text x="106" y="220" fill="#79c0ff" font-size="9" text-anchor="middle">N20轴</text>
    <!-- 履带轮廓虚线 -->
    <rect x="30" y="165" width="150" height="105" rx="32" fill="none" stroke="#8b949e" stroke-dasharray="5,4" stroke-width="1.5"/>
    <text x="101" y="290" fill="#e6edf3" font-size="11" text-anchor="middle">机身长 80.8mm (履带约60mm)</text>
  </g>

  <!-- 3. 俯视图 (Top View) -->
  <g transform="translate(690, 100)">
    <text x="108" y="-12" fill="#58a6ff" font-size="13" text-anchor="middle">俯视图 (顶部 Ø55 四麦灯环)</text>
    <rect x="0" y="25" width="217" height="202" rx="8" fill="#2d333b" stroke="#adbac7" stroke-width="2"/>
    <!-- 15° 斜面投影 -->
    <rect x="0" y="25" width="217" height="30" rx="4" fill="#373e47" stroke="#768390" stroke-width="1"/>
    <text x="108" y="44" fill="#8b949e" font-size="10" text-anchor="middle">前脸 15° 斜面区</text>
    <!-- Ø55 四麦灯环 -->
    <circle cx="108" cy="140" r="70" fill="#161b22" stroke="#58a6ff" stroke-width="2.5"/>
    <circle cx="108" cy="140" r="52" fill="none" stroke="#3fb950" stroke-dasharray="4,4" stroke-width="1.5"/>
    <rect x="86" y="123" width="44" height="34" rx="4" fill="#0d1117" stroke="#8b949e" stroke-width="1.2"/>
    <text x="108" y="144" fill="#8b949e" font-size="9" text-anchor="middle">穿线孔</text>
    <text x="108" y="95" fill="#79c0ff" font-size="10" text-anchor="middle">135° 朝前</text>
    <text x="108" y="250" fill="#e6edf3" font-size="11" text-anchor="middle">顶部完全敞开，不挡拾音与灯环</text>
  </g>
</svg>"""
    with open(path, "w", encoding="utf-8") as f:
        f.write(svg)


def main():
    chassis = build_chassis()
    chassis_path = os.path.join(HERE, "minibot_chassis.stl")
    chassis.save_stl(chassis_path)
    print(f"Generated {chassis_path}: {len(chassis.tris)} tris, bbox={tuple(round(v,2) for v in chassis.bbox())}")

    top = build_top_shell()
    top_path = os.path.join(HERE, "minibot_top_shell.stl")
    top.save_stl(top_path)
    print(f"Generated {top_path}: {len(top.tris)} tris, bbox={tuple(round(v,2) for v in top.bbox())}")

    scad_path = os.path.join(HERE, "minibot_case.scad")
    with open(scad_path, "w", encoding="utf-8") as f:
        f.write(SCAD_SRC)
    print(f"Generated {scad_path}")

    svg_path = os.path.join(HERE, "preview_case.svg")
    save_preview_svg(svg_path)
    print(f"Generated {svg_path}")


if __name__ == "__main__":
    main()
