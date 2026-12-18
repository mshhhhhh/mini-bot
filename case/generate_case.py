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

CHASSIS_H = 31.0  # 下底盘总高（紧凑低重心版）
TOP_H     = 54.0  # 上盖高度（紧凑容纳上方居中 2.42 寸大屏 + 下巴居中 OV2640）
TILT_DEG  = 15.0  # 正面仰角

# PCB M3 孔距
PCB_HOLE_X = 71.0 / 2.0  # 35.5
PCB_HOLE_Y = 63.0 / 2.0  # 31.5
PCB_Z      = 21.0        # PCB 底面高度（紧贴 18650 电池上方，压低整机高度）

# N20 电机 (12x10x24 + 10mm 轴) —— 适配链齿指尖陀螺履带（大头在前、小头在后）
# 中心距 C=31.0mm，15T/9T 分度圆半径差 ΔR=6.0mm => ΔY=30.4mm, ΔZ=-6.0mm
N20_Y   = -9.0
N20_Z   = 11.0
TRACK_C = 31.0
TRACK_DR = 6.0
SMALL_Y = N20_Y + math.sqrt(TRACK_C**2 - TRACK_DR**2)  # +21.41mm
SMALL_Z = N20_Z - TRACK_DR                             # 5.0mm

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

    def add_cyl_z(self, cx, cy, z0, z1, r, segs=32):
        """沿 Z 轴的实心圆柱"""
        bc = (cx, cy, z0)
        tc = (cx, cy, z1)
        for i in range(segs):
            a0 = 2.0 * math.pi * i / segs
            a1 = 2.0 * math.pi * (i + 1) / segs
            b0 = (cx + r * math.cos(a0), cy + r * math.sin(a0), z0)
            b1 = (cx + r * math.cos(a1), cy + r * math.sin(a1), z0)
            t0 = (cx + r * math.cos(a0), cy + r * math.sin(a0), z1)
            t1 = (cx + r * math.cos(a1), cy + r * math.sin(a1), z1)
            self.add_quad(b0, b1, t1, t0)  # side
            self.add_tri(tc, t0, t1)       # top
            self.add_tri(bc, b1, b0)       # bottom

    def add_d_ring_z(self, cx, cy, z0, z1, r_out, r_in, d_flat, segs=48):
        """沿 Z 轴的外圆内 D 型孔轴套（内孔在 +X 侧按 x <= d_flat 平切）"""
        for i in range(segs):
            a0 = 2.0 * math.pi * i / segs
            a1 = 2.0 * math.pi * (i + 1) / segs
            c0, s0 = math.cos(a0), math.sin(a0)
            c1, s1 = math.cos(a1), math.sin(a1)
            ox0, oy0 = cx + r_out * c0, cy + r_out * s0
            ox1, oy1 = cx + r_out * c1, cy + r_out * s1
            ix0, iy0 = cx + min(r_in * c0, d_flat), cy + r_in * s0
            ix1, iy1 = cx + min(r_in * c1, d_flat), cy + r_in * s1
            ob0 = (ox0, oy0, z0); ob1 = (ox1, oy1, z0)
            ot0 = (ox0, oy0, z1); ot1 = (ox1, oy1, z1)
            ib0 = (ix0, iy0, z0); ib1 = (ix1, iy1, z0)
            it0 = (ix0, iy0, z1); it1 = (ix1, iy1, z1)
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

    # 3. 左墙 (-X): N20 左电机轴孔 (大轮) + 小链轮/连杆 M3 固定孔 + ESP32 USB 调试口 (U型槽)
    left_cuts = [
        (N20_Y - 2.6, N20_Y + 2.6, N20_Z - 2.6, N20_Z + 2.6),
        (SMALL_Y - 1.7, SMALL_Y + 1.7, SMALL_Z - 1.7, SMALL_Z + 1.7),
        (8.0, 32.0, 22.0, CHASSIS_H),
    ]
    m.add_wall_with_cutouts_x(-ox, -ix, -iy, iy, WALL, CHASSIS_H, left_cuts)

    # 4. 右墙 (+X): N20 右电机轴孔 (大轮) + 小链轮/连杆 M3 固定孔 + Type-C 充电口 + 横置电源开关槽
    right_cuts_inner = [
        (N20_Y - 2.6, N20_Y + 2.6, N20_Z - 2.6, N20_Z + 2.6),
        (SMALL_Y - 1.7, SMALL_Y + 1.7, SMALL_Z - 1.7, SMALL_Z + 1.7),
        (-18.0, -5.0, 22.0, CHASSIS_H),
        (12.5, 25.5, 21.5, CHASSIS_H),
    ]
    right_cuts_outer = [
        (N20_Y - 2.6, N20_Y + 2.6, N20_Z - 2.6, N20_Z + 2.6),
        (SMALL_Y - 1.7, SMALL_Y + 1.7, SMALL_Z - 1.7, SMALL_Z + 1.7),
        (-18.0, -5.0, 22.0, CHASSIS_H),
        (10.0, 28.0, 21.5, CHASSIS_H),
    ]
    x_mid = ix + WALL / 2.0
    m.add_wall_with_cutouts_x(ix, x_mid, -iy, iy, WALL, CHASSIS_H, right_cuts_inner)
    m.add_wall_with_cutouts_x(x_mid, ox, -iy, iy, WALL, CHASSIS_H, right_cuts_outer)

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
        # 内侧尾挡板（宽 1.2mm，恰好与喇叭框外壁 ±15.3 对齐无重叠）
        end_x0 = mx1 if side == -1 else mx0 - 1.2
        end_x1 = mx1 + 1.2 if side == -1 else mx0
        m.add_box(end_x0, N20_Y - 8.5, WALL, end_x1, N20_Y + 8.5, N20_Z + 5.5)

    # 6. 18650 电池仓限位挡板 (Ø18.6x66mm 横放于 Y=23mm)
    m.add_box(-33.5, BAT_Y - 11.5, WALL, 33.5, BAT_Y - 9.3, 14.0)
    m.add_box(-33.5, BAT_Y + 9.3, WALL, 33.5, BAT_Y + 11.5, 14.0)
    m.add_box(-35.7, BAT_Y - 11.5, WALL, -33.5, BAT_Y + 11.5, 14.0)
    m.add_box(33.5, BAT_Y - 11.5, WALL, 35.7, BAT_Y + 11.5, 14.0)

    # 7. GS28 4Ω 3W 喇叭固定框 (28.0x28.0x13mm, 位于前下部 Y=-21mm)
    m.add_box(-15.3, SPK_Y - 14.2, WALL, -14.0, SPK_Y + 14.2, 13.0)
    m.add_box(14.0, SPK_Y - 14.2, WALL, 15.3, SPK_Y + 14.2, 13.0)
    m.add_box(-15.3, SPK_Y + 14.0, WALL, 15.3, SPK_Y + 15.5, 13.0)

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
    # 下巴居中: OV2640 镜头 (Ø16.8mm 方形开孔 16.8x16.8mm, 居中于 X=0, Z=11.6)
    # 上方居中: 2.42 寸 OLED 大屏 (外形 71x43.5mm, 可视视窗 56.0x28.0mm, 居中于 X=0, Z=37.0)
    front_cuts = [
        (-8.4, 8.4, 3.2, 20.0),        # 下巴居中 OV2640 镜头孔 (16.8x16.8mm)
        (-28.0, 28.0, 23.0, 51.0),     # 上方居中 2.42 寸 OLED 大视窗 (56x28mm)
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

    # 6. 下沿合盖止口唇边（插入下底盘内腔 2.5mm，避开四角螺丝耳及左右两侧 U 型接口/开关槽）
    m.add_box(-33.5, iy - 2.0, -2.5, 33.5, iy - 0.4, 0.0)           # 后侧止口
    m.add_box(-ix + 0.4, -30.5, -2.5, -ix + 2.0, 6.5, 0.0)          # 左侧止口（避开 ESP32 USB）
    m.add_box(ix - 2.0, -30.5, -2.5, ix - 0.4, -19.5, 0.0)          # 右前止口（避开 Type-C）
    m.add_box(ix - 2.0, -3.5, -2.5, ix - 0.4, 11.0, 0.0)            # 右中止口（避开 Type-C 与 SW1）

    return m


# ==================== Part 3: 指尖陀螺履带转接套件 (方案 A，左右全套免支撑) ====================
def build_wheel_kit():
    """
    一次打印左右全套 6 个零件（全部底面平放 Z=0，免支撑）：
      - 2x N20 D型轴 → 大链轮 5 销转接卡盘（外径 22.8mm，5颗 Ø3.2mm 销钉均布 R=8.9mm 插入腰形孔）
      - 2x 大轮内侧隔套垫圈（外径 10mm，内孔 6.4mm，厚 2.5mm，保证 8.5mm 链条不刮底盘侧壁）
      - 2x 小轮 M3 滑动轴套（法兰厚 2.5mm + Ø5.6×4.0mm 滑动轴颈 + Ø3.4mm M3通孔，锁死连杆且小轮顺滑空转）
    """
    m = Mesh()

    # 1. 左右 2 个 N20 D型轴 5 销转接卡盘 (位于 X=-16, +16, Y=0)
    for cx in (-16.0, 16.0):
        cy = 0.0
        # 底座圆盘 (R=11.4mm, 厚 2.6mm，中心带 Ø3.3mm D型通孔，平切 d_flat=1.15mm)
        m.add_d_ring_z(cx, cy, 0.0, 2.6, r_out=11.4, r_in=1.65, d_flat=1.15, segs=48)
        # 中心定位轴套 (外径 Ø5.6mm 插进大链轮 Ø6mm 孔定心，高 Z=2.6..7.6mm 深入咬合 N20 轴)
        m.add_d_ring_z(cx, cy, 2.6, 7.6, r_out=2.8, r_in=1.65, d_flat=1.15, segs=48)
        # 5 颗传扭圆销 (Ø3.2mm, 均布 R=8.9mm, 高 Z=2.6..5.8mm 插入大链轮 5 个腰形孔)
        for k in range(5):
            ang = 2.0 * math.pi * k / 5.0
            px = cx + 8.9 * math.cos(ang)
            py = cy + 8.9 * math.sin(ang)
            m.add_cyl_z(px, py, 2.6, 5.8, r=1.6, segs=24)

    # 2. 左右 2 个大轮内侧隔套垫圈 (位于 X=-16, +16, Y=24)
    for cx in (-16.0, 16.0):
        m.add_ring_z(cx, 24.0, 0.0, 2.5, r_in=3.2, r_out=5.0, segs=32)

    # 3. 左右 2 个小轮 M3 滑动轴套 (位于 X=-16, +16, Y=40)
    for cx in (-16.0, 16.0):
        # 底座隔套法兰 (外径 10mm, 内孔 3.4mm, 厚 2.5mm)
        m.add_ring_z(cx, 40.0, 0.0, 2.5, r_in=1.7, r_out=5.0, segs=32)
        # 滑动轴颈 (外径 5.6mm 适配 Ø6mm 小轮孔, 内孔 3.4mm 穿 M3 螺丝, 高 4.0mm 容纳连杆+小轮且不压死)
        m.add_ring_z(cx, 40.0, 2.5, 6.5, r_in=1.7, r_out=2.8, segs=32)

    # 4. 2.0x2.0mm 水口连杆框架（将 6 个零件连成单一整体，防嘉立创检测为装配体；打印后用斜口钳剪断即可）
    # 前横杆：连接左右大链轮卡盘 (Y=0, 外半径 11.4 -> 深入 1.0mm)
    m.add_box(-5.6, -1.0, 0.0, 5.6, 1.0, 2.0)
    # 后横杆：连接左右小轮滑动轴套底座 (Y=40, 外半径 5.0 -> 深入 0.8mm)
    m.add_box(-11.8, 39.0, 0.0, 11.8, 41.0, 2.0)
    # 左右竖杆：连接 大卡盘 -> 大轮隔套垫圈 -> 小轮滑动轴套
    for cx in (-16.0, 16.0):
        m.add_box(cx - 1.0, 10.4, 0.0, cx + 1.0, 19.8, 2.0)
        m.add_box(cx - 1.0, 28.2, 0.0, cx + 1.0, 35.8, 2.0)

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
"""


# ==================== 生成三视图 SVG 预览 ====================
def save_preview_svg(path):
    svg = f"""<svg xmlns="http://www.w3.org/2000/svg" width="960" height="460" viewBox="0 0 960 460" style="background:#141820;font-family:sans-serif">
  <text x="24" y="34" fill="#e6edf3" font-size="18" font-weight="bold">MiniBot 瓦力风外壳（矮胖紧凑版 · 2.42 寸大屏 + 下巴摄像头 · 15° 仰角）</text>
  <text x="24" y="56" fill="#8b949e" font-size="12">整机主体 86.8×80.8×85mm（近 1:1 萌系比例）| 78×70mm 主板 + 双 N20 + 18650 + GS28 喇叭 + 2.42" OLED + 下巴 OV2640 + Ø55 四麦</text>

  <!-- 1. 正视图 (Front View) -->
  <g transform="translate(60, 100)">
    <text x="108" y="-10" fill="#58a6ff" font-size="13" text-anchor="middle">正视图 (Front · 大屏+下巴镜头)</text>
    <!-- 顶部四麦灯环座 -->
    <rect x="38" y="14" width="141" height="10" rx="3" fill="#1f6feb" stroke="#58a6ff" stroke-width="1.5"/>
    <text x="108" y="9" fill="#79c0ff" font-size="10" text-anchor="middle">ES7210 Ø55 灯环</text>
    <!-- 上盖 (54mm高) -->
    <rect x="0" y="24" width="217" height="135" rx="6" fill="#2d333b" stroke="#adbac7" stroke-width="2"/>
    <!-- 瓦力帽檐 -->
    <rect x="-2" y="24" width="221" height="7" rx="2" fill="#444c56" stroke="#adbac7" stroke-width="1.2"/>
    <!-- 上方居中 2.42 寸 OLED 大屏视窗 (56x28mm) -->
    <rect x="38" y="34" width="140" height="70" rx="6" fill="#0d1117" stroke="#58a6ff" stroke-width="2.2"/>
    <!-- 萌系双眼表情示意 -->
    <rect x="64" y="53" width="26" height="31" rx="10" fill="#58a6ff"/>
    <rect x="126" y="53" width="26" height="31" rx="10" fill="#58a6ff"/>
    <circle cx="72" cy="62" r="4" fill="#e6edf3"/>
    <circle cx="134" cy="62" r="4" fill="#e6edf3"/>
    <!-- 下巴居中 OV2640 镜头 -->
    <circle cx="108" cy="130" r="19" fill="#0d1117" stroke="#f0883e" stroke-width="2.5"/>
    <circle cx="108" cy="130" r="8.5" fill="#1f242c" stroke="#f0883e" stroke-width="1.5"/>
    <text x="155" y="133" fill="#f0883e" font-size="9">下巴 OV2640</text>
    <text x="108" y="157" fill="#79c0ff" font-size="9" text-anchor="middle">2.42" OLED (56×28mm)</text>
    <!-- 下底盘 (31mm高) -->
    <rect x="0" y="159" width="217" height="78" rx="4" fill="#22272e" stroke="#768390" stroke-width="2"/>
    <text x="108" y="196" fill="#8b949e" font-size="11" text-anchor="middle">下底盘 (31mm高)</text>
    <text x="108" y="213" fill="#6e7681" font-size="10" text-anchor="middle">内含 双N20 + 18650 + GS28喇叭</text>
    <text x="108" y="260" fill="#e6edf3" font-size="11" text-anchor="middle">机身宽 86.8mm × 总高 85mm</text>
  </g>

  <!-- 2. 侧视图 (Right Side View, 显示 15° 仰角 & 右侧接口) -->
  <g transform="translate(410, 100)">
    <text x="100" y="-10" fill="#58a6ff" font-size="13" text-anchor="middle">右侧视图 (15° 仰角 &amp; 充电/开关口)</text>
    <!-- 顶部四麦 -->
    <rect x="52" y="14" width="136" height="10" rx="3" fill="#1f6feb" stroke="#58a6ff" stroke-width="1.5"/>
    <!-- 15° 倾斜上盖 (54mm高) -->
    <polygon points="0,159 36,24 202,24 202,159" fill="#2d333b" stroke="#adbac7" stroke-width="2"/>
    <!-- 帽檐 -->
    <rect x="26" y="24" width="12" height="7" fill="#444c56" stroke="#adbac7" stroke-width="1.2"/>
    <text x="2" y="95" fill="#f0883e" font-size="11">15°仰角</text>
    <!-- 下底盘 (31mm高) -->
    <rect x="0" y="159" width="202" height="78" rx="4" fill="#22272e" stroke="#768390" stroke-width="2"/>
    <!-- Type-C 充电口 (U型槽) & 横置电源开关 (U型槽+外侧指槽) -->
    <rect x="55" y="159" width="32" height="23" rx="2" fill="#0d1117" stroke="#3fb950" stroke-width="1.8"/>
    <text x="71" y="196" fill="#3fb950" font-size="9" text-anchor="middle">Type-C充电(U槽)</text>
    <!-- 18mm 外侧指槽示意 -->
    <rect x="125" y="159" width="45" height="24" rx="2" fill="#1b2028" stroke="#d29922" stroke-dasharray="3,2" stroke-width="1.2"/>
    <!-- 13mm 贯穿开关 U 槽 -->
    <rect x="131" y="159" width="33" height="24" rx="2" fill="#0d1117" stroke="#d29922" stroke-width="1.8"/>
    <text x="147" y="196" fill="#d29922" font-size="9" text-anchor="middle">横置开关(U槽+指槽)</text>
    <!-- 链齿指尖陀螺履带轮廓示意 (前大轮 Y=-9 Z=11, 后小轮 Y=+21.4 Z=5) -->
    <polygon points="48,187 170,213 170,253 48,253" fill="none" stroke="#8b949e" stroke-dasharray="4,3" stroke-width="1.5"/>
    <!-- 大轮 N20 主动轴孔 -->
    <circle cx="78" cy="212" r="24" fill="none" stroke="#58a6ff" stroke-dasharray="3,2" stroke-width="1.3"/>
    <circle cx="78" cy="212" r="7" fill="#0d1117" stroke="#58a6ff" stroke-width="2"/>
    <text x="78" y="200" fill="#79c0ff" font-size="9" text-anchor="middle">N20大轮</text>
    <!-- 小轮 M3 从动固定孔 -->
    <circle cx="154" cy="227" r="15" fill="none" stroke="#f0883e" stroke-dasharray="3,2" stroke-width="1.3"/>
    <circle cx="154" cy="227" r="4.5" fill="#0d1117" stroke="#f0883e" stroke-width="2"/>
    <text x="154" y="218" fill="#f0883e" font-size="9" text-anchor="middle">M3小轮</text>
    <text x="101" y="268" fill="#e6edf3" font-size="11" text-anchor="middle">机身长 80.8mm（底盘离地 ~6.5mm）</text>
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

    kit = build_wheel_kit()
    kit_path = os.path.join(HERE, "minibot_wheel_kit.stl")
    kit.save_stl(kit_path)
    print(f"Generated {kit_path}: {len(kit.tris)} tris, bbox={tuple(round(v,2) for v in kit.bbox())}")

    scad_path = os.path.join(HERE, "minibot_case.scad")
    with open(scad_path, "w", encoding="utf-8") as f:
        f.write(SCAD_SRC)
    print(f"Generated {scad_path}")

    svg_path = os.path.join(HERE, "preview_case.svg")
    save_preview_svg(svg_path)
    print(f"Generated {svg_path}")


if __name__ == "__main__":
    main()
