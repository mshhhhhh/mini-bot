#!/usr/bin/env python3
"""
MiniBot 铜丝焊接外壳（Freeform Copper Wireframe）工程蓝图生成器
生成 wireframe_blueprint.svg：
  - 正视图 (Front View, -Y)
  - 右侧视图 (Right Side View, +X，含 15° 仰角与大小履带链轮几何关系)
  - 俯视图 (Top View, +Z，含 Ø56mm ES7210 托环与主板孔位)
  - 3D 等轴测铜丝骨架透视图 (Isometric 3D Wireframe)
"""
import math
import os

HERE = os.path.dirname(os.path.abspath(__file__))

# ==================== 核心尺寸参数 (mm) ====================
W = 84.0          # 底框中心线宽 (X: -42 .. +42)
L = 76.0          # 底框中心线长 (Y: -38 .. +38, Y负=前, Y正=后)
Z_WAIST = 30.0    # 腰框高度
Z_TOP = 82.0      # 顶框高度
TILT_DEG = 15.0   # 正面仰角
DX_TILT = (Z_TOP - Z_WAIST) * math.tan(math.radians(TILT_DEG))  # ~13.93 mm
Y_TOP_FRONT = -L / 2.0 + DX_TILT  # ~-24.07 mm
VISOR_EXT = 6.0   # 遮阳帽檐前伸

PCB_HX = 35.5     # 71 / 2
PCB_HY = 31.5     # 63 / 2
PCB_Z = 22.0

N20_Y = -9.0
N20_Z = 11.0
SMALL_Y = 21.41
SMALL_Z = 5.0
BIG_R = 16.5      # 大链轮含链条外半径约 16.5mm
SMALL_R = 10.5    # 小链轮含链条外半径约 10.5mm

BAT_Y = 23.0
BAT_Z = 10.0
SPK_Y = -21.0

MIC_CY = (Y_TOP_FRONT + L / 2.0) / 2.0  # ~+7.0 mm
MIC_R = 28.0      # Ø56mm 托环半径

# 正面 15° 斜面上的 Y(z) 计算函数 (z >= Z_WAIST)
def front_y(z):
    if z <= Z_WAIST:
        return -L / 2.0
    return -L / 2.0 + (z - Z_WAIST) * math.tan(math.radians(TILT_DEG))


def generate_svg():
    # SVG 画布尺寸 1280 x 900
    svg = []
    svg.append('<?xml version="1.0" encoding="UTF-8"?>')
    svg.append('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1280 900" width="1280" height="900">')
    svg.append('''  <defs>
    <style>
      .bg { fill: #0f141c; }
      .panel { fill: #151c27; stroke: #273345; stroke-width: 1.5; rx: 10; }
      .title { fill: #f4f7fb; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 20px; font-weight: bold; }
      .subtitle { fill: #9fb0c7; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 13px; }
      .view-title { fill: #f0b37e; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 15px; font-weight: bold; }
      .label { fill: #cbd6e6; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 11px; }
      .dim { fill: #76c7ff; font-family: "Consolas", "Microsoft YaHei", monospace; font-size: 11px; }
      .dim-line { stroke: #4fa3e0; stroke-width: 1; stroke-dasharray: 3,2; }
      .wire-main { stroke: #d97a43; stroke-width: 3.4; stroke-linecap: round; stroke-linejoin: round; fill: none; }
      .wire-sub { stroke: #f2b06b; stroke-width: 2.1; stroke-linecap: round; stroke-linejoin: round; fill: none; }
      .wire-back { stroke: #8c4f2b; stroke-width: 2.0; stroke-linecap: round; stroke-linejoin: round; fill: none; stroke-dasharray: 4,3; }
      .comp-pcb { fill: rgba(46, 160, 67, 0.20); stroke: #3fb950; stroke-width: 1.4; }
      .comp-oled { fill: rgba(56, 139, 253, 0.22); stroke: #58a6ff; stroke-width: 1.4; }
      .comp-cam { fill: rgba(163, 113, 247, 0.25); stroke: #bc8cff; stroke-width: 1.4; }
      .comp-bat { fill: rgba(248, 81, 73, 0.20); stroke: #f85149; stroke-width: 1.4; }
      .comp-motor { fill: rgba(210, 153, 34, 0.22); stroke: #d29922; stroke-width: 1.4; }
      .comp-track { fill: rgba(139, 148, 158, 0.16); stroke: #8b949e; stroke-width: 1.6; stroke-dasharray: 5,3; }
      .comp-mic { fill: rgba(57, 211, 83, 0.14); stroke: #56d364; stroke-width: 1.3; stroke-dasharray: 4,2; }
      .solder { fill: #e6edf3; stroke: #484f58; stroke-width: 0.9; }
      .nut { fill: #e3b341; stroke: #8c6614; stroke-width: 1.2; }
      .ground { stroke: #3d4d63; stroke-width: 1.5; stroke-dasharray: 6,4; }
    </style>
  </defs>''')

    svg.append('  <rect class="bg" x="0" y="0" width="1280" height="900"/>')

    # Header
    svg.append('  <text class="title" x="30" y="38">MiniBot 铜丝焊接外壳（Freeform Copper Wireframe）设计蓝图</text>')
    svg.append('  <text class="subtitle" x="30" y="60">主体外轮廓 86 × 78 × 84 mm | 主骨架 Ø2.0mm 硬紫铜丝（橙粗线）| 造型与托架 Ø1.5mm（浅金细线）| 银点 = 缠绕满锡焊点 | 单位：mm</text>')

    # Legend
    lx = 860
    svg.append(f'  <line class="wire-main" x1="{lx}" y1="30" x2="{lx+26}" y2="30"/><text class="label" x="{lx+34}" y="34">Ø2.0mm 主骨架</text>')
    svg.append(f'  <line class="wire-sub" x1="{lx+135}" y1="30" x2="{lx+161}" y2="30"/><text class="label" x="{lx+169}" y="34">Ø1.5mm 造型/托架</text>')
    svg.append(f'  <circle class="solder" cx="{lx+290}" cy="30" r="3.5"/><text class="label" x="{lx+300}" y="34">焊点</text>')
    svg.append(f'  <circle class="nut" cx="{lx+345}" cy="30" r="4.2"/><text class="label" x="{lx+355}" y="34">焊M3铜螺母</text>')

    # 4 Panels
    panels = [
        (25, 78, 595, 390, "① 正视图（车头方向，看 15° 仰角脸 + OLED + OV2640）"),
        (640, 78, 615, 390, "② 右侧视图（+X 方向，看 15° 仰角 + 履带几何 + 内部堆叠）"),
        (25, 488, 595, 390, "③ 俯视图（+Z 方向，看 Ø56mm 麦阵托环 + PCB 孔位）"),
        (640, 488, 615, 390, "④ 3D 等轴测铜丝骨架透视图（防滚架整体结构）"),
    ]
    for px, py, pw, ph, ptitle in panels:
        svg.append(f'  <rect class="panel" x="{px}" y="{py}" width="{pw}" height="{ph}"/>')
        svg.append(f'  <text class="view-title" x="{px+16}" y="{py+28}">{ptitle}</text>')

    # ==========================================================
    # VIEW 1: FRONT VIEW (X -> sx, Z -> sy), scale = 3.0 px/mm
    # Origin (X=0, Z=0) at (322, 412)
    # ==========================================================
    s1 = 3.0
    ox1, oy1 = 322.0, 412.0
    def p1(x, z):
        return (ox1 + x * s1, oy1 - z * s1)

    # Ground line (Z = -6.5mm)
    gx0, gy0 = p1(-78, -6.5)
    gx1, gy1 = p1(78, -6.5)
    svg.append(f'  <line class="ground" x1="{gx0:.1f}" y1="{gy0:.1f}" x2="{gx1:.1f}" y2="{gy1:.1f}"/>')
    svg.append(f'  <text class="label" x="{gx1-52:.1f}" y="{gy1-5:.1f}">桌面 (离地6.5)</text>')

    # Left & Right track silhouettes
    for side in (-1, 1):
        tx = side * (W / 2.0 + 9.0)
        x0, y0 = p1(tx - 4.5, N20_Z + BIG_R)
        svg.append(f'  <rect class="comp-track" x="{x0:.1f}" y="{y0:.1f}" width="{9.0*s1:.1f}" height="{(N20_Z+BIG_R+6.5)*s1:.1f}" rx="4"/>')
    svg.append(f'  <text class="label" x="{p1(-59, 2)[0]:.1f}" y="{p1(-59, 2)[1]:.1f}">左履带</text>')
    svg.append(f'  <text class="label" x="{p1(48, 2)[0]:.1f}" y="{p1(48, 2)[1]:.1f}">右履带</text>')

    # Internal components (Front projection)
    # GS28 Speaker
    sx0, sy0 = p1(-14, 14)
    svg.append(f'  <rect class="comp-motor" x="{sx0:.1f}" y="{sy0:.1f}" width="{28*s1:.1f}" height="{13*s1:.1f}" rx="2"/>')
    svg.append(f'  <text class="label" x="{ox1-24:.1f}" y="{sy0+24:.1f}">GS28喇叭</text>')

    # PCB
    px0, py0 = p1(-39, PCB_Z + 1.6)
    svg.append(f'  <rect class="comp-pcb" x="{px0:.1f}" y="{py0:.1f}" width="{78*s1:.1f}" height="{1.6*s1:.1f}"/>')
    svg.append(f'  <text class="label" x="{p1(46, PCB_Z+3)[0]:.1f}" y="{p1(46, PCB_Z+3)[1]:.1f}">PCB(Z=22)</text>')

    # 2.42" OLED (71x43.5 projected on 15° -> visual area ~56x28)
    olx, oly = p1(-35.5, 79)
    svg.append(f'  <rect class="comp-oled" x="{olx:.1f}" y="{oly:.1f}" width="{71*s1:.1f}" height="{26*s1:.1f}" rx="3"/>')
    svg.append(f'  <text class="label" x="{ox1-46:.1f}" y="{oly+44:.1f}">2.42寸 OLED 表情屏</text>')

    # OV2640 Camera lens
    cx, cy = p1(0, 42)
    svg.append(f'  <circle class="comp-cam" cx="{cx:.1f}" cy="{cy:.1f}" r="{8.0*s1:.1f}"/>')
    svg.append(f'  <text class="label" x="{cx+28:.1f}" y="{cy+4:.1f}">OV2640 镜头</text>')

    # ES7210 top disc edge
    mx0, my0 = p1(-27.5, Z_TOP + 4.0)
    svg.append(f'  <rect class="comp-mic" x="{mx0:.1f}" y="{my0:.1f}" width="{55*s1:.1f}" height="{3.0*s1:.1f}" rx="1"/>')
    svg.append(f'  <text class="label" x="{ox1-48:.1f}" y="{my0-6:.1f}">ES7210 四麦灯环 (Ø55)</text>')

    # Copper main frame (Front view)
    main_lines_1 = [
        ((-W/2, 0), (W/2, 0)),           # bottom bar
        ((-W/2, Z_WAIST), (W/2, Z_WAIST)), # waist bar
        ((-W/2, Z_TOP), (W/2, Z_TOP)),   # top bar
        ((-W/2, 0), (-W/2, Z_TOP)),      # left pillar
        ((W/2, 0), (W/2, Z_TOP)),        # right pillar
    ]
    for (ax, az), (bx, bz) in main_lines_1:
        x0, y0 = p1(ax, az)
        x1, y1 = p1(bx, bz)
        svg.append(f'  <line class="wire-main" x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}"/>')

    # Copper sub wires (Front view: OLED rails, Cam ring, Visor, Mic ring)
    sub_lines_1 = [
        ((-W/2, 53), (W/2, 53)),         # OLED bottom rail
        ((-W/2, 79), (W/2, 79)),         # OLED top rail
        ((-W/2, 42), (-8.5, 42)),        # Cam left strut
        ((8.5, 42), (W/2, 42)),          # Cam right strut
        ((-W/2, Z_TOP-2.5), (W/2, Z_TOP-2.5)), # Visor front edge
        ((-28, Z_TOP+2), (28, Z_TOP+2)), # Mic ring base
    ]
    for (ax, az), (bx, bz) in sub_lines_1:
        x0, y0 = p1(ax, az)
        x1, y1 = p1(bx, bz)
        svg.append(f'  <line class="wire-sub" x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}"/>')
    svg.append(f'  <circle class="wire-sub" cx="{cx:.1f}" cy="{cy:.1f}" r="{8.5*s1:.1f}"/>')

    # Solder dots (Front)
    for sx, sz in [(-W/2, 0), (W/2, 0), (-W/2, Z_WAIST), (W/2, Z_WAIST), (-W/2, Z_TOP), (W/2, Z_TOP),
                   (-W/2, 53), (W/2, 53), (-W/2, 79), (W/2, 79), (-W/2, 42), (W/2, 42)]:
        dx, dy = p1(sx, sz)
        svg.append(f'  <circle class="solder" cx="{dx:.1f}" cy="{dy:.1f}" r="3.2"/>')

    # Dimensions (Front)
    d1x0, d1y0 = p1(-W/2, -13)
    d1x1, d1y1 = p1(W/2, -13)
    svg.append(f'  <line class="dim-line" x1="{d1x0:.1f}" y1="{d1y0:.1f}" x2="{d1x1:.1f}" y2="{d1y1:.1f}"/>')
    svg.append(f'  <text class="dim" x="{ox1-46:.1f}" y="{d1y0+14:.1f}">骨架中心宽 84 (外86)</text>')

    # ==========================================================
    # VIEW 2: RIGHT SIDE VIEW (Y -> sx, Z -> sy), scale = 3.0 px/mm
    # -Y (Front) on Left, +Y (Rear) on Right
    # Origin (Y=0, Z=0) at (945, 412)
    # ==========================================================
    s2 = 3.0
    ox2, oy2 = 945.0, 412.0
    def p2(y, z):
        return (ox2 + y * s2, oy2 - z * s2)

    # Ground line
    gx0, gy0 = p2(-62, -6.5)
    gx1, gy1 = p2(65, -6.5)
    svg.append(f'  <line class="ground" x1="{gx0:.1f}" y1="{gy0:.1f}" x2="{gx1:.1f}" y2="{gy1:.1f}"/>')
    svg.append(f'  <text class="label" x="{gx0:.1f}" y="{gy0-6:.1f}">← 车头 (-Y)</text>')
    svg.append(f'  <text class="label" x="{gx1-56:.1f}" y="{gy1-6:.1f}">车尾 (+Y) →</text>')

    # Internal components (Side view)
    # 18650 Battery
    bx, by = p2(BAT_Y, BAT_Z)
    svg.append(f'  <circle class="comp-bat" cx="{bx:.1f}" cy="{by:.1f}" r="{9.0*s2:.1f}"/>')
    svg.append(f'  <text class="label" x="{bx-16:.1f}" y="{by+4:.1f}">18650</text>')

    # GS28 Speaker
    spx, spy = p2(SPK_Y - 14, 14)
    svg.append(f'  <rect class="comp-motor" x="{spx:.1f}" y="{spy:.1f}" width="{28*s2:.1f}" height="{13*s2:.1f}" rx="2"/>')
    svg.append(f'  <text class="label" x="{spx+12:.1f}" y="{spy+23:.1f}">喇叭</text>')

    # PCB
    pcx, pcy = p2(-35, PCB_Z + 1.6)
    svg.append(f'  <rect class="comp-pcb" x="{pcx:.1f}" y="{pcy:.1f}" width="{70*s2:.1f}" height="{1.6*s2:.1f}"/>')
    svg.append(f'  <text class="label" x="{p2(37, PCB_Z+3)[0]:.1f}" y="{p2(37, PCB_Z+3)[1]:.1f}">PCB+Type-C/开关(全敞开)</text>')

    # Track wheels (Big front wheel + Small rear wheel + belt tangents)
    big_x, big_y = p2(N20_Y, N20_Z)
    sml_x, sml_y = p2(SMALL_Y, SMALL_Z)
    svg.append(f'  <circle class="comp-track" cx="{big_x:.1f}" cy="{big_y:.1f}" r="{BIG_R*s2:.1f}"/>')
    svg.append(f'  <circle class="comp-track" cx="{sml_x:.1f}" cy="{sml_y:.1f}" r="{SMALL_R*s2:.1f}"/>')
    # Bottom tangent (horizontal at Z = -5.5) & Top tangent
    bt0 = p2(N20_Y, N20_Z - BIG_R)
    bt1 = p2(SMALL_Y, SMALL_Z - SMALL_R)
    tt0 = p2(N20_Y + 3, N20_Z + BIG_R - 0.3)
    tt1 = p2(SMALL_Y + 2, SMALL_Z + SMALL_R - 0.2)
    svg.append(f'  <line class="comp-track" x1="{bt0[0]:.1f}" y1="{bt0[1]:.1f}" x2="{bt1[0]:.1f}" y2="{bt1[1]:.1f}"/>')
    svg.append(f'  <line class="comp-track" x1="{tt0[0]:.1f}" y1="{tt0[1]:.1f}" x2="{tt1[0]:.1f}" y2="{tt1[1]:.1f}"/>')

    # ES7210 top disc
    mcx, mcy = p2(MIC_CY - 27.5, Z_TOP + 4.0)
    svg.append(f'  <rect class="comp-mic" x="{mcx:.1f}" y="{mcy:.1f}" width="{55*s2:.1f}" height="{3.0*s2:.1f}" rx="1"/>')

    # Copper main frame (Side view)
    side_main = [
        ((-L/2, 0), (L/2, 0)),                     # bottom rail
        ((-L/2, Z_WAIST), (L/2, Z_WAIST)),         # waist rail
        ((Y_TOP_FRONT, Z_TOP), (L/2, Z_TOP)),      # top rail
        ((L/2, 0), (L/2, Z_TOP)),                  # rear pillar
        ((-L/2, 0), (-L/2, Z_WAIST)),              # front lower pillar
        ((-L/2, Z_WAIST), (Y_TOP_FRONT, Z_TOP)),   # front 15° tilted pillar
        # Track diagonal reinforcement strut A7
        ((-L/2, 16), (N20_Y, N20_Z)),
        ((N20_Y, N20_Z), (SMALL_Y, SMALL_Z)),
        ((SMALL_Y, SMALL_Z), (L/2, 0)),
    ]
    for (ay, az), (by_, bz) in side_main:
        x0, y0 = p2(ay, az)
        x1, y1 = p2(by_, bz)
        svg.append(f'  <line class="wire-main" x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}"/>')

    # Visor & Mic support (Sub wires)
    vx0, vy0 = p2(Y_TOP_FRONT, Z_TOP)
    vx1, vy1 = p2(Y_TOP_FRONT - VISOR_EXT, Z_TOP)
    svg.append(f'  <line class="wire-sub" x1="{vx0:.1f}" y1="{vy0:.1f}" x2="{vx1:.1f}" y2="{vy1:.1f}"/>')
    svg.append(f'  <text class="label" x="{vx1-38:.1f}" y="{vy1-6:.1f}">帽檐+6</text>')

    # N20 shaft & Small wheel M3 welded nut
    svg.append(f'  <circle class="solder" cx="{big_x:.1f}" cy="{big_y:.1f}" r="4.5"/>')
    svg.append(f'  <circle class="nut" cx="{sml_x:.1f}" cy="{sml_y:.1f}" r="5.0"/>')
    svg.append(f'  <text class="dim" x="{big_x-56:.1f}" y="{big_y-16:.1f}">N20大轮(-9,11)</text>')
    svg.append(f'  <text class="dim" x="{sml_x+12:.1f}" y="{sml_y-12:.1f}">焊M3螺母(+21.4,5)</text>')
    svg.append(f'  <text class="dim" x="{p2(3, 18)[0]:.1f}" y="{p2(3, 18)[1]:.1f}">中心距31.0</text>')

    # 15° angle annotation
    ax0, ay0 = p2(-L/2, Z_WAIST)
    ax1, ay1 = p2(-L/2, Z_TOP)
    svg.append(f'  <line class="dim-line" x1="{ax0:.1f}" y1="{ay0:.1f}" x2="{ax1:.1f}" y2="{ay1:.1f}"/>')
    svg.append(f'  <text class="dim" x="{ax1-2:.1f}" y="{ay1+24:.1f}">15° 仰角</text>')

    # Height dimensions
    hz0 = p2(L/2 + 12, 0)
    hz1 = p2(L/2 + 12, Z_WAIST)
    hz2 = p2(L/2 + 12, Z_TOP)
    svg.append(f'  <line class="dim-line" x1="{hz0[0]:.1f}" y1="{hz0[1]:.1f}" x2="{hz2[0]:.1f}" y2="{hz2[1]:.1f}"/>')
    svg.append(f'  <text class="dim" x="{hz1[0]+6:.1f}" y="{(hz0[1]+hz1[1])/2:.1f}">腰高 30</text>')
    svg.append(f'  <text class="dim" x="{hz2[0]+6:.1f}" y="{(hz1[1]+hz2[1])/2:.1f}">总高 82</text>')

    # ==========================================================
    # VIEW 3: TOP VIEW (X -> sx, Y -> sy), scale = 3.2 px/mm
    # -Y (Front) at Top, +Y (Rear) at Bottom
    # Origin (X=0, Y=0) at (322, 690)
    # ==========================================================
    s3 = 3.2
    ox3, oy3 = 322.0, 690.0
    def p3(x, y):
        return (ox3 + x * s3, oy3 + y * s3)

    # PCB outline (78 x 70)
    px0, py0 = p3(-39, -35)
    svg.append(f'  <rect class="comp-pcb" x="{px0:.1f}" y="{py0:.1f}" width="{78*s3:.1f}" height="{70*s3:.1f}" rx="8"/>')

    # Bottom frame (dashed back)
    bx0, by0 = p3(-W/2, -L/2)
    svg.append(f'  <rect class="wire-back" x="{bx0:.1f}" y="{by0:.1f}" width="{W*s3:.1f}" height="{L*s3:.1f}" rx="3"/>')

    # Top frame (solid main)
    tx0, ty0 = p3(-W/2, Y_TOP_FRONT)
    svg.append(f'  <rect class="wire-main" x="{tx0:.1f}" y="{ty0:.1f}" width="{W*s3:.1f}" height="{(L/2 - Y_TOP_FRONT)*s3:.1f}" rx="3"/>')

    # Visor U-bar
    vx0, vy0 = p3(-W/2, Y_TOP_FRONT - VISOR_EXT)
    svg.append(f'  <polyline class="wire-sub" points="{p3(-W/2, Y_TOP_FRONT)[0]:.1f},{p3(-W/2, Y_TOP_FRONT)[1]:.1f} {vx0:.1f},{vy0:.1f} {p3(W/2, Y_TOP_FRONT-VISOR_EXT)[0]:.1f},{p3(W/2, Y_TOP_FRONT-VISOR_EXT)[1]:.1f} {p3(W/2, Y_TOP_FRONT)[0]:.1f},{p3(W/2, Y_TOP_FRONT)[1]:.1f}"/>')

    # Front tilted pillars projection
    for sx in (-W/2, W/2):
        a = p3(sx, -L/2)
        b = p3(sx, Y_TOP_FRONT)
        svg.append(f'  <line class="wire-main" x1="{a[0]:.1f}" y1="{a[1]:.1f}" x2="{b[0]:.1f}" y2="{b[1]:.1f}"/>')

    # ES7210 Ø56mm ring + 4 radial struts to top frame corners
    mcx3, mcy3 = p3(0, MIC_CY)
    svg.append(f'  <circle class="comp-mic" cx="{mcx3:.1f}" cy="{mcy3:.1f}" r="{27.5*s3:.1f}"/>')
    svg.append(f'  <circle class="wire-sub" cx="{mcx3:.1f}" cy="{mcy3:.1f}" r="{MIC_R*s3:.1f}"/>')
    for cx_c, cy_c in [(-W/2, Y_TOP_FRONT), (W/2, Y_TOP_FRONT), (-W/2, L/2), (W/2, L/2)]:
        dx, dy = cx_c - 0.0, cy_c - MIC_CY
        dist = math.hypot(dx, dy)
        rx, ry = dx / dist * MIC_R, MIC_CY + dy / dist * MIC_R
        a = p3(rx, ry)
        b = p3(cx_c, cy_c)
        svg.append(f'  <line class="wire-sub" x1="{a[0]:.1f}" y1="{a[1]:.1f}" x2="{b[0]:.1f}" y2="{b[1]:.1f}"/>')

    # PCB 4x M3 mounting nuts
    for hx in (-PCB_HX, PCB_HX):
        for hy in (-PCB_HY, PCB_HY):
            nx, ny = p3(hx, hy)
            svg.append(f'  <circle class="nut" cx="{nx:.1f}" cy="{ny:.1f}" r="4.5"/>')

    # Direction & labels
    svg.append(f'  <text class="label" x="{ox3-45:.1f}" y="{p3(0, -L/2-10)[1]:.1f}">▲ 车头正前方 (-Y)</text>')
    svg.append(f'  <text class="label" x="{mcx3-52:.1f}" y="{mcy3+4:.1f}">ES7210 Ø56 铜环</text>')
    svg.append(f'  <text class="dim" x="{mcx3-44:.1f}" y="{mcy3+20:.1f}">135° 朝向正前方</text>')
    svg.append(f'  <text class="dim" x="{p3(W/2+6, -15)[0]:.1f}" y="{p3(W/2+6, -15)[1]:.1f}">右侧全敞开:</text>')
    svg.append(f'  <text class="label" x="{p3(W/2+6, -6)[0]:.1f}" y="{p3(W/2+6, -6)[1]:.1f}">Type-C + 电源开关</text>')
    svg.append(f'  <text class="dim" x="{p3(-W/2-62, -15)[0]:.1f}" y="{p3(-W/2-62, -15)[1]:.1f}">左侧全敞开:</text>')
    svg.append(f'  <text class="label" x="{p3(-W/2-62, -6)[0]:.1f}" y="{p3(-W/2-62, -6)[1]:.1f}">ESP32 USB口</text>')

    # ==========================================================
    # VIEW 4: ISOMETRIC 3D WIREFRAME VIEW
    # Camera looking from Front-Right-Top
    # ==========================================================
    ox4, oy4 = 948.0, 775.0
    s4 = 2.65
    # Rotate around Z by -32 deg, tilt down by 24 deg
    az = math.radians(34.0)
    el = math.radians(22.0)
    def p4(x, y, z):
        # Note: -Y is front, so let front-right be toward viewer:
        # Rotate (x, y)
        xr = x * math.cos(az) + y * math.sin(az)
        yr = -x * math.sin(az) + y * math.cos(az)
        sx = ox4 + xr * s4
        sy = oy4 - (z * math.cos(el) - yr * math.sin(el)) * s4
        return (sx, sy)

    def draw_3d_line(a, b, cls="wire-main"):
        x0, y0 = p4(*a)
        x1, y1 = p4(*b)
        svg.append(f'  <line class="{cls}" x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}"/>')

    # Back / hidden main frame edges first
    back_edges = [
        ((-W/2, L/2, 0), (W/2, L/2, 0)),
        ((-W/2, L/2, 0), (-W/2, -L/2, 0)),
        ((-W/2, L/2, 0), (-W/2, L/2, Z_TOP)),
        ((-W/2, L/2, Z_WAIST), (W/2, L/2, Z_WAIST)),
        ((-W/2, L/2, Z_WAIST), (-W/2, -L/2, Z_WAIST)),
        # Bottom crossbars A6
        ((-W/2, -28, 0), (W/2, -28, 0)),
        ((-W/2, -1, 0), (W/2, -1, 0)),
        ((-W/2, 31, 0), (W/2, 31, 0)),
    ]
    for a, b in back_edges:
        draw_3d_line(a, b, "wire-back")

    # PCB translucent polygon at Z=22
    pcb_pts = [p4(-39, -35, PCB_Z), p4(39, -35, PCB_Z), p4(39, 35, PCB_Z), p4(-39, 35, PCB_Z)]
    pts_str = " ".join(f"{x:.1f},{y:.1f}" for x, y in pcb_pts)
    svg.append(f'  <polygon class="comp-pcb" points="{pts_str}"/>')

    # Front / visible main frame edges
    front_edges = [
        # Bottom front & right
        ((-W/2, -L/2, 0), (W/2, -L/2, 0)),
        ((W/2, -L/2, 0), (W/2, L/2, 0)),
        # Waist front & right
        ((-W/2, -L/2, Z_WAIST), (W/2, -L/2, Z_WAIST)),
        ((W/2, -L/2, Z_WAIST), (W/2, L/2, Z_WAIST)),
        # Top rectangle
        ((-W/2, Y_TOP_FRONT, Z_TOP), (W/2, Y_TOP_FRONT, Z_TOP)),
        ((W/2, Y_TOP_FRONT, Z_TOP), (W/2, L/2, Z_TOP)),
        ((W/2, L/2, Z_TOP), (-W/2, L/2, Z_TOP)),
        ((-W/2, L/2, Z_TOP), (-W/2, Y_TOP_FRONT, Z_TOP)),
        # Pillars: Front-Left, Front-Right, Rear-Right
        ((-W/2, -L/2, 0), (-W/2, -L/2, Z_WAIST)),
        ((-W/2, -L/2, Z_WAIST), (-W/2, Y_TOP_FRONT, Z_TOP)),
        ((W/2, -L/2, 0), (W/2, -L/2, Z_WAIST)),
        ((W/2, -L/2, Z_WAIST), (W/2, Y_TOP_FRONT, Z_TOP)),
        ((W/2, L/2, 0), (W/2, L/2, Z_TOP)),
        # Right track reinforcement strut A7
        ((W/2, -L/2, 16), (W/2, N20_Y, N20_Z)),
        ((W/2, N20_Y, N20_Z), (W/2, SMALL_Y, SMALL_Z)),
        ((W/2, SMALL_Y, SMALL_Z), (W/2, L/2, 0)),
    ]
    for a, b in front_edges:
        draw_3d_line(a, b, "wire-main")

    # Sub-wires in 3D: Visor, OLED rails, Cam ring, Top Mic ring
    draw_3d_line((-W/2, Y_TOP_FRONT, Z_TOP), (-W/2, Y_TOP_FRONT - VISOR_EXT, Z_TOP), "wire-sub")
    draw_3d_line((W/2, Y_TOP_FRONT, Z_TOP), (W/2, Y_TOP_FRONT - VISOR_EXT, Z_TOP), "wire-sub")
    draw_3d_line((-W/2, Y_TOP_FRONT - VISOR_EXT, Z_TOP), (W/2, Y_TOP_FRONT - VISOR_EXT, Z_TOP), "wire-sub")

    # OLED rails on 15° slope
    for z_rail in (53.0, 79.0):
        yr = front_y(z_rail)
        draw_3d_line((-W/2, yr, z_rail), (W/2, yr, z_rail), "wire-sub")
    # OLED translucent screen
    o_pts = [
        p4(-35, front_y(53), 53), p4(35, front_y(53), 53),
        p4(35, front_y(79), 79), p4(-35, front_y(79), 79),
    ]
    svg.append(f'  <polygon class="comp-oled" points="{" ".join(f"{x:.1f},{y:.1f}" for x, y in o_pts)}"/>')

    # Camera bar + ring at z=42
    yc = front_y(42.0)
    draw_3d_line((-W/2, yc, 42.0), (-8.5, yc, 42.0), "wire-sub")
    draw_3d_line((8.5, yc, 42.0), (W/2, yc, 42.0), "wire-sub")
    cam_ring_pts = []
    for i in range(25):
        ang = 2 * math.pi * i / 24
        rx = 8.5 * math.cos(ang)
        dz = 8.5 * math.sin(ang)
        cam_ring_pts.append(p4(rx, front_y(42.0 + dz), 42.0 + dz))
    svg.append(f'  <polyline class="wire-sub" points="{" ".join(f"{x:.1f},{y:.1f}" for x, y in cam_ring_pts)}"/>')

    # Top ES7210 Ø56mm ring in 3D + 4 struts
    mic_pts = []
    for i in range(37):
        ang = 2 * math.pi * i / 36
        mic_pts.append(p4(MIC_R * math.cos(ang), MIC_CY + MIC_R * math.sin(ang), Z_TOP + 2.0))
    svg.append(f'  <polyline class="wire-sub" points="{" ".join(f"{x:.1f},{y:.1f}" for x, y in mic_pts)}"/>')
    for cx_c, cy_c in [(-W/2, Y_TOP_FRONT), (W/2, Y_TOP_FRONT), (-W/2, L/2), (W/2, L/2)]:
        dx, dy = cx_c, cy_c - MIC_CY
        dist = math.hypot(dx, dy)
        draw_3d_line((dx / dist * MIC_R, MIC_CY + dy / dist * MIC_R, Z_TOP + 2.0), (cx_c, cy_c, Z_TOP), "wire-sub")

    # Welded M3 nut on right track strut
    nx4, ny4 = p4(W/2, SMALL_Y, SMALL_Z)
    svg.append(f'  <circle class="nut" cx="{nx4:.1f}" cy="{ny4:.1f}" r="4.8"/>')

    # Key solder joints in 3D
    for pt in [(-W/2, -L/2, 0), (W/2, -L/2, 0), (W/2, L/2, 0),
               (-W/2, -L/2, Z_WAIST), (W/2, -L/2, Z_WAIST), (W/2, L/2, Z_WAIST),
               (-W/2, Y_TOP_FRONT, Z_TOP), (W/2, Y_TOP_FRONT, Z_TOP), (W/2, L/2, Z_TOP), (-W/2, L/2, Z_TOP)]:
        sx, sy = p4(*pt)
        svg.append(f'  <circle class="solder" cx="{sx:.1f}" cy="{sy:.1f}" r="3.2"/>')

    svg.append('  <text class="label" x="665" y="858">提示：铜丝骨架可先用 1:1 打印的三视图贴在木板上定位点焊，再用 Ø0.8mm 细铜丝缠绕节点满焊加固。</text>')
    svg.append('</svg>')

    out_path = os.path.join(HERE, "wireframe_blueprint.svg")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(svg))
    print(f"Generated: {out_path}")


if __name__ == "__main__":
    generate_svg()
