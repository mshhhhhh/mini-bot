#!/usr/bin/env python3
"""
MiniBot 铜棒焊接框架图生成器 (copper_rod_frame.svg)
包含：
  1. 3D 等轴测铜棒框架总装图（标注每根铜棒编号 R1~R8 / S1~S7 与长度 cm）
  2. PCB 与铜棒底框连接节点放大剖面图（R7 铜棒 + 焊 M3 螺母 + M3x20 铜柱 + PCB）
  3. 底层平面布棒图（Z=0 俯视，精准展示 R7 对齐 PCB 四角孔、喇叭/电机/电池位）
"""
import math
import os

HERE = os.path.dirname(os.path.abspath(__file__))

W = 84.0
L = 76.0
Z_WAIST = 30.0
Z_TOP = 82.0
Y_TOP_FRONT = -24.0
VISOR_EXT = 8.0
PCB_Z = 22.0
PCB_HX = 35.5
PCB_HY = 31.5
N20_Y, N20_Z = -9.0, 11.0
SMALL_Y, SMALL_Z = 21.41, 5.0
MIC_CY, MIC_R = 7.0, 28.0


def front_y(z):
    if z <= Z_WAIST:
        return -L / 2.0
    return -L / 2.0 + (z - Z_WAIST) * (14.0 / 52.0)


def build_svg():
    svg = []
    svg.append('<?xml version="1.0" encoding="UTF-8"?>')
    svg.append('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1320 860" width="1320" height="860">')
    svg.append('''  <defs>
    <style>
      .bg { fill: #0e131b; }
      .panel { fill: #151c27; stroke: #283548; stroke-width: 1.5; rx: 10; }
      .title { fill: #f4f7fb; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 20px; font-weight: bold; }
      .subtitle { fill: #9bb0c9; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 13px; }
      .ptitle { fill: #f2b47e; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 15px; font-weight: bold; }
      .rod-main { stroke: #e07b3c; stroke-width: 4.2; stroke-linecap: round; fill: none; }
      .rod-back { stroke: #8c4d27; stroke-width: 2.6; stroke-linecap: round; stroke-dasharray: 5,3; fill: none; }
      .rod-sub { stroke: #f2c16b; stroke-width: 2.4; stroke-linecap: round; fill: none; }
      .pcb-fill { fill: rgba(46, 160, 67, 0.22); stroke: #3fb950; stroke-width: 1.6; }
      .comp-oled { fill: rgba(56, 139, 253, 0.20); stroke: #58a6ff; stroke-width: 1.3; }
      .comp-bat { fill: rgba(248, 81, 73, 0.20); stroke: #f85149; stroke-width: 1.4; }
      .comp-spk { fill: rgba(210, 153, 34, 0.22); stroke: #d29922; stroke-width: 1.4; }
      .comp-n20 { fill: rgba(163, 113, 247, 0.22); stroke: #bc8cff; stroke-width: 1.4; }
      .solder { fill: #e6edf3; stroke: #3b4450; stroke-width: 1.0; }
      .nut { fill: #e3b341; stroke: #7d5b10; stroke-width: 1.3; }
      .brass { fill: #d4a438; stroke: #7d5b10; stroke-width: 1.4; }
      .insul { fill: #ff7b72; stroke: #a12c26; stroke-width: 1.0; }
      .screw { fill: #8b949e; stroke: #30363d; stroke-width: 1.2; }
      .tag-r { fill: #ff9c59; font-family: "Consolas", "Microsoft YaHei", monospace; font-size: 12px; font-weight: bold; }
      .tag-s { fill: #ffd77a; font-family: "Consolas", "Microsoft YaHei", monospace; font-size: 11px; font-weight: bold; }
      .txt { fill: #d0dbe8; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 11.5px; }
      .dim { fill: #76c7ff; font-family: "Consolas", "Microsoft YaHei", monospace; font-size: 11px; }
      .leader { stroke: #6a829e; stroke-width: 1; stroke-dasharray: 2,2; fill: none; }
    </style>
  </defs>''')

    svg.append('  <rect class="bg" x="0" y="0" width="1320" height="860"/>')
    svg.append('  <text class="title" x="28" y="36">MiniBot 纯直切铜棒焊接框架图（共 39 根铜棒 | 含 PCB 连接大样与底框排布）</text>')
    svg.append('  <text class="subtitle" x="28" y="58">橙粗线 = Ø2.0mm 主承重直铜棒（R1~R8，23根） | 金细线 = Ø1.5mm 功能辅杆（S1~S7，16根） | 金圆点 = 焊死的 M3 黄铜螺母</text>')

    # 3 Panels
    svg.append('  <rect class="panel" x="25" y="76" width="760" height="760"/>')
    svg.append('  <text class="ptitle" x="42" y="104">① 3D 铜棒焊接框架总装图（标注各编号与单根厘米长度）</text>')

    svg.append('  <rect class="panel" x="805" y="76" width="490" height="360"/>')
    svg.append('  <text class="ptitle" x="822" y="104">② PCB 与铜棒底框连接节点大样（四角 M3 铜柱法）</text>')

    svg.append('  <rect class="panel" x="805" y="454" width="490" height="382"/>')
    svg.append('  <text class="ptitle" x="822" y="482">③ 底层铜棒排布俯视图（Z = 0，直接对齐 PCB 四角孔）</text>')

    # ==========================================================
    # PANEL 1: 3D ISOMETRIC ROD FRAME WITH LABELS
    # ==========================================================
    ox, oy = 405.0, 665.0
    sc = 4.65
    az = math.radians(33.0)
    el = math.radians(21.0)

    def p3d(x, y, z):
        xr = x * math.cos(az) + y * math.sin(az)
        yr = -x * math.sin(az) + y * math.cos(az)
        return (ox + xr * sc, oy - (z * math.cos(el) - yr * math.sin(el)) * sc)

    def line3d(a, b, cls="rod-main"):
        x0, y0 = p3d(*a)
        x1, y1 = p3d(*b)
        svg.append(f'  <line class="{cls}" x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}"/>')

    # Back hidden rods
    back_rods = [
        ((-W/2, L/2, 0), (W/2, L/2, 0)),           # R1 bottom rear
        ((-W/2, L/2, 0), (-W/2, -L/2, 0)),         # R2 bottom left
        ((-W/2, L/2, 0), (-W/2, L/2, Z_TOP)),      # R4 rear left pillar
        ((-W/2, L/2, Z_WAIST), (W/2, L/2, Z_WAIST)),   # R1 waist rear
        ((-W/2, L/2, Z_WAIST), (-W/2, -L/2, Z_WAIST)), # R2 waist left
        # R7 bottom crossbars (Y = -31.5, -1, +31.5)
        ((-W/2, -PCB_HY, 0), (W/2, -PCB_HY, 0)),
        ((-W/2, -1.0, 0), (W/2, -1.0, 0)),
        ((-W/2, PCB_HY, 0), (W/2, PCB_HY, 0)),
        # S7 battery support
        ((-W/2, 13.0, 0), (W/2, 13.0, 0)),
    ]
    for a, b in back_rods:
        line3d(a, b, "rod-back")

    # 4 M3 copper standoffs from R7 (Z=0) to PCB (Z=22)
    for hx in (-PCB_HX, PCB_HX):
        for hy in (-PCB_HY, PCB_HY):
            b0 = p3d(hx, hy, 0)
            b1 = p3d(hx, hy, PCB_Z)
            svg.append(f'  <line stroke="#d4a438" stroke-width="4.5" x1="{b0[0]:.1f}" y1="{b0[1]:.1f}" x2="{b1[0]:.1f}" y2="{b1[1]:.1f}"/>')
            svg.append(f'  <circle class="nut" cx="{b0[0]:.1f}" cy="{b0[1]:.1f}" r="4.5"/>')

    # Translucent PCB at Z=22
    pcb_poly = [p3d(-39, -35, PCB_Z), p3d(39, -35, PCB_Z), p3d(39, 35, PCB_Z), p3d(-39, 35, PCB_Z)]
    svg.append(f'  <polygon class="pcb-fill" points="{" ".join(f"{x:.1f},{y:.1f}" for x,y in pcb_poly)}"/>')
    pc_lbl = p3d(0, 12, PCB_Z)
    svg.append(f'  <text class="txt" x="{pc_lbl[0]-58:.1f}" y="{pc_lbl[1]:.1f}" fill="#56d364">MiniBot PCB (Z=2.2cm)</text>')

    # Visible main Ø2.0mm rods
    main_rods = [
        ((-W/2, -L/2, 0), (W/2, -L/2, 0)),             # R1 bottom front
        ((W/2, -L/2, 0), (W/2, L/2, 0)),               # R2 bottom right
        ((-W/2, -L/2, Z_WAIST), (W/2, -L/2, Z_WAIST)), # R1 waist front
        ((W/2, -L/2, Z_WAIST), (W/2, L/2, Z_WAIST)),   # R2 waist right
        ((-W/2, Y_TOP_FRONT, Z_TOP), (W/2, Y_TOP_FRONT, Z_TOP)), # R1 top front
        ((-W/2, L/2, Z_TOP), (W/2, L/2, Z_TOP)),       # R1 top rear
        ((W/2, Y_TOP_FRONT, Z_TOP), (W/2, L/2, Z_TOP)), # R3 top right
        ((-W/2, Y_TOP_FRONT, Z_TOP), (-W/2, L/2, Z_TOP)), # R3 top left
        ((W/2, L/2, 0), (W/2, L/2, Z_TOP)),            # R4 rear right pillar
        ((-W/2, -L/2, 0), (-W/2, -L/2, Z_WAIST)),      # R5 front-left lower
        ((W/2, -L/2, 0), (W/2, -L/2, Z_WAIST)),        # R5 front-right lower
        ((-W/2, -L/2, Z_WAIST), (-W/2, Y_TOP_FRONT, Z_TOP)), # R6 front-left upper 15°
        ((W/2, -L/2, Z_WAIST), (W/2, Y_TOP_FRONT, Z_TOP)),   # R6 front-right upper 15°
        # R8 right track diagonal strut: (-38, 16.7) -> (+38, 1.7) passing (-9,11) & (+21.4,5)
        ((W/2, -L/2, 16.7), (W/2, L/2, 1.7)),
    ]
    for a, b in main_rods:
        line3d(a, b, "rod-main")

    # Sub rods Ø1.5mm
    # S4 Visor
    line3d((-W/2, Y_TOP_FRONT, Z_TOP), (-W/2, Y_TOP_FRONT - VISOR_EXT, Z_TOP), "rod-sub")
    line3d((W/2, Y_TOP_FRONT, Z_TOP), (W/2, Y_TOP_FRONT - VISOR_EXT, Z_TOP), "rod-sub")
    line3d((-W/2, Y_TOP_FRONT - VISOR_EXT, Z_TOP), (W/2, Y_TOP_FRONT - VISOR_EXT, Z_TOP), "rod-sub")

    # S1 OLED rails + translucent OLED
    for zr in (53.0, 79.0):
        line3d((-W/2, front_y(zr), zr), (W/2, front_y(zr), zr), "rod-sub")
    oled_poly = [p3d(-35, front_y(53), 53), p3d(35, front_y(53), 53), p3d(35, front_y(79), 79), p3d(-35, front_y(79), 79)]
    svg.append(f'  <polygon class="comp-oled" points="{" ".join(f"{x:.1f},{y:.1f}" for x,y in oled_poly)}"/>')

    # S2 & S3 Camera bar + Ø17mm ring
    yc = front_y(42.0)
    line3d((-W/2, yc, 42.0), (-8.5, yc, 42.0), "rod-sub")
    line3d((8.5, yc, 42.0), (W/2, yc, 42.0), "rod-sub")
    cam_pts = [p3d(8.5*math.cos(2*math.pi*i/24), front_y(42+8.5*math.sin(2*math.pi*i/24)), 42+8.5*math.sin(2*math.pi*i/24)) for i in range(25)]
    svg.append(f'  <polyline class="rod-sub" points="{" ".join(f"{x:.1f},{y:.1f}" for x,y in cam_pts)}"/>')

    # S5a & S5b Top ES7210 ring + 4 radial struts
    mic_pts = [p3d(MIC_R*math.cos(2*math.pi*i/36), MIC_CY + MIC_R*math.sin(2*math.pi*i/36), Z_TOP + 2.0) for i in range(37)]
    svg.append(f'  <polyline class="rod-sub" points="{" ".join(f"{x:.1f},{y:.1f}" for x,y in mic_pts)}"/>')
    for cx_c, cy_c in [(-W/2, Y_TOP_FRONT), (W/2, Y_TOP_FRONT), (-W/2, L/2), (W/2, L/2)]:
        dx, dy = cx_c, cy_c - MIC_CY
        d = math.hypot(dx, dy)
        line3d((dx/d*MIC_R, MIC_CY + dy/d*MIC_R, Z_TOP + 2.0), (cx_c, cy_c, Z_TOP), "rod-sub")

    # Welded M3 nut on R8 for small sprocket + N20 point
    n20_p = p3d(W/2, N20_Y, N20_Z)
    sml_p = p3d(W/2, SMALL_Y, SMALL_Z)
    svg.append(f'  <circle class="solder" cx="{n20_p[0]:.1f}" cy="{n20_p[1]:.1f}" r="5.5"/>')
    svg.append(f'  <circle class="nut" cx="{sml_p[0]:.1f}" cy="{sml_p[1]:.1f}" r="6.2"/>')

    # Key solder joint dots
    for pt in [(-W/2,-L/2,0),(W/2,-L/2,0),(W/2,L/2,0),(-W/2,-L/2,Z_WAIST),(W/2,-L/2,Z_WAIST),(W/2,L/2,Z_WAIST),
               (-W/2,Y_TOP_FRONT,Z_TOP),(W/2,Y_TOP_FRONT,Z_TOP),(W/2,L/2,Z_TOP),(-W/2,L/2,Z_TOP)]:
        sx, sy = p3d(*pt)
        svg.append(f'  <circle class="solder" cx="{sx:.1f}" cy="{sy:.1f}" r="4.0"/>')

    # Callout labels on 3D view
    def callout(pt3d, dx, dy, text, cls="tag-r"):
        x0, y0 = p3d(*pt3d)
        x1, y1 = x0 + dx, y0 + dy
        svg.append(f'  <line class="leader" x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}"/>')
        svg.append(f'  <text class="{cls}" x="{x1+4 if dx>=0 else x1-len(text)*6.5:.1f}" y="{y1+4:.1f}">{text}</text>')

    callout((0, -L/2, 0), -95, 55, "R1 底前梁 8.4cm", "tag-r")
    callout((W/2, 0, 0), 75, 42, "R2 底纵梁 7.6cm", "tag-r")
    callout((W/2, L/2, 46), 55, 0, "R4 后立柱 8.2cm", "tag-r")
    callout((-W/2, -L/2, 15), -110, 5, "R5 前下柱 3.0cm", "tag-r")
    callout((-W/2, front_y(60), 60), -118, -10, "R6 前斜柱 5.4cm(15°)", "tag-r")
    callout((W/2, 10, Z_TOP), 62, -16, "R3 顶纵梁 6.2cm", "tag-r")
    callout((W/2, SMALL_Y, SMALL_Z), 85, 18, "R8 履带斜撑 7.8cm (焊M3螺母)", "tag-r")
    callout((0, Y_TOP_FRONT - VISOR_EXT, Z_TOP), -110, -45, "S4b 帽檐 8.4cm + S4a 0.8cm×2", "tag-s")
    callout((0, MIC_CY + MIC_R, Z_TOP + 2), 45, -45, "S5a Ø5.6cm麦阵环(展开18cm) + S5b 2.5cm×4", "tag-s")
    callout((25, front_y(79), 79), -135, -30, "S1 OLED屏轨 8.4cm×2", "tag-s")
    callout((0, front_y(42), 42), -145, 22, "S3 镜头环(6cm) + S2 3.4cm×2", "tag-s")

    svg.append('  <text class="txt" x="45" y="814">注：左侧结构与右侧完全对称；右侧腰框(Z=3.0cm)刚好在 Type-C 与电源开关上方，接口全敞开不遮挡。</text>')

    # ==========================================================
    # PANEL 2: PCB CONNECTION DETAIL (CROSS SECTION)
    # ==========================================================
    cx2 = 1050.0
    # R7 copper rod horizontal cross-section
    svg.append(f'  <rect x="850" y="346" width="400" height="16" rx="8" fill="#e07b3c" stroke="#8c451c" stroke-width="1.5"/>')
    svg.append(f'  <text class="tag-r" x="858" y="382">R7 底层横梁 Ø2.0mm（位于 Y = ±31.5mm）</text>')

    # Welded M3 brass nut on top of R7
    svg.append(f'  <rect class="nut" x="{cx2-22}" y="324" width="44" height="22" rx="2"/>')
    # Solder fillets
    svg.append(f'  <polygon class="solder" points="{cx2-34},346 {cx2-22},346 {cx2-22},334"/>')
    svg.append(f'  <polygon class="solder" points="{cx2+34},346 {cx2+22},346 {cx2+22},334"/>')
    svg.append(f'  <line class="leader" x1="{cx2+24}" y1="336" x2="{cx2+85}" y2="336"/>')
    svg.append(f'  <text class="txt" x="{cx2+90}" y="340">M3 黄铜螺母（细铜丝缠绕满焊）</text>')

    # M3x20 brass standoff (male-female or female-female + screw)
    svg.append(f'  <rect class="brass" x="{cx2-16}" y="210" width="32" height="114" rx="2"/>')
    svg.append(f'  <rect class="screw" x="{cx2-9}" y="324" width="18" height="22"/>')
    svg.append(f'  <line class="leader" x1="{cx2+18}" y1="268" x2="{cx2+85}" y2="268"/>')
    svg.append(f'  <text class="txt" x="{cx2+90}" y="264">M3 × 20mm 单头/双通铜柱</text>')
    svg.append(f'  <text class="dim" x="{cx2+90}" y="282">将 PCB 精准架高至 Z = 2.2cm</text>')

    # Nylon insulating washer + Kapton tape under PCB
    svg.append(f'  <rect class="insul" x="{cx2-24}" y="201" width="48" height="9" rx="1"/>')
    svg.append(f'  <line class="leader" x1="{cx2-26}" y1="205" x2="{cx2-90}" y2="225"/>')
    svg.append(f'  <text class="txt" x="830" y="229">M3 尼龙绝缘垫片</text>')
    svg.append(f'  <text class="dim" x="830" y="246">(PCB背面贴绝缘胶带)</text>')

    # PCB board
    svg.append(f'  <rect class="pcb-fill" x="865" y="182" width="370" height="19" rx="2"/>')
    svg.append(f'  <text class="txt" x="875" y="196" fill="#56d364">MiniBot 主板 PCB (78×70mm, 四角 Ø3.2mm 孔)</text>')

    # Top M3 screw locking PCB
    svg.append(f'  <rect class="screw" x="{cx2-17}" y="164" width="34" height="18" rx="3"/>')
    svg.append(f'  <rect class="screw" x="{cx2-9}" y="182" width="18" height="32"/>')
    svg.append(f'  <line class="leader" x1="{cx2+19}" y1="173" x2="{cx2+85}" y2="155"/>')
    svg.append(f'  <text class="txt" x="{cx2+90}" y="159">顶部 M3×6 螺丝锁紧</text>')
    svg.append(f'  <text class="dim" x="830" y="138">优点：PCB 变身刚性中层“腰骨”，可随时拧螺丝拆装维修！</text>')

    # ==========================================================
    # PANEL 3: BOTTOM LAYER ROD LAYOUT (TOP VIEW, Z = 0)
    # ==========================================================
    ox3, oy3 = 1050.0, 650.0
    s3 = 3.2
    def pbot(x, y):
        return (ox3 + x * s3, oy3 + y * s3)

    # Components footprints
    # GS28 Speaker (-14..14, -35..-7)
    sp0 = pbot(-14, -35)
    svg.append(f'  <rect class="comp-spk" x="{sp0[0]:.1f}" y="{sp0[1]:.1f}" width="{28*s3:.1f}" height="{28*s3:.1f}" rx="3"/>')
    svg.append(f'  <text class="txt" x="{ox3-26:.1f}" y="{pbot(0, -21)[1]+4:.1f}">GS28喇叭</text>')

    # Dual N20 Motors
    for side in (-1, 1):
        mx0 = -41 if side == -1 else 17
        mp = pbot(mx0, -15)
        svg.append(f'  <rect class="comp-n20" x="{mp[0]:.1f}" y="{mp[1]:.1f}" width="{24*s3:.1f}" height="{12*s3:.1f}" rx="2"/>')
        svg.append(f'  <text class="txt" x="{mp[0]+14:.1f}" y="{mp[1]+23:.1f}">N20电机</text>')

    # 18650 Battery (-32.5..32.5, 14..32)
    bp = pbot(-32.5, 14)
    svg.append(f'  <rect class="comp-bat" x="{bp[0]:.1f}" y="{bp[1]:.1f}" width="{65*s3:.1f}" height="{18*s3:.1f}" rx="8"/>')
    svg.append(f'  <text class="txt" x="{ox3-48:.1f}" y="{pbot(0, 23)[1]+4:.1f}">18650 电池 (Ø18×65)</text>')

    # Bottom frame R1 & R2
    bf = pbot(-W/2, -L/2)
    svg.append(f'  <rect class="rod-main" x="{bf[0]:.1f}" y="{bf[1]:.1f}" width="{W*s3:.1f}" height="{L*s3:.1f}" rx="2"/>')

    # R7 x 3 (Y = -31.5, -1.0, +31.5)
    for ry in (-PCB_HY, -1.0, PCB_HY):
        a, b = pbot(-W/2, ry), pbot(W/2, ry)
        svg.append(f'  <line class="rod-main" x1="{a[0]:.1f}" y1="{a[1]:.1f}" x2="{b[0]:.1f}" y2="{b[1]:.1f}"/>')

    # S6 x 2 speaker rails (X = ±14.5, Y = -38 .. -1)
    for sx in (-14.5, 14.5):
        a, b = pbot(sx, -L/2), pbot(sx, -1.0)
        svg.append(f'  <line class="rod-sub" x1="{a[0]:.1f}" y1="{a[1]:.1f}" x2="{b[0]:.1f}" y2="{b[1]:.1f}"/>')

    # S7 battery front rail (Y = +13.0)
    a, b = pbot(-W/2, 13.0), pbot(W/2, 13.0)
    svg.append(f'  <line class="rod-sub" x1="{a[0]:.1f}" y1="{a[1]:.1f}" x2="{b[0]:.1f}" y2="{b[1]:.1f}"/>')

    # 4 welded M3 nuts on R7 at (±35.5, ±31.5)
    for hx in (-PCB_HX, PCB_HX):
        for hy in (-PCB_HY, PCB_HY):
            np_ = pbot(hx, hy)
            svg.append(f'  <circle class="nut" cx="{np_[0]:.1f}" cy="{np_[1]:.1f}" r="5.5"/>')

    # Labels on Panel 3
    svg.append(f'  <text class="dim" x="{ox3-42:.1f}" y="{pbot(0, -L/2-6)[1]:.1f}">▲ 车头 (-Y) R1=8.4cm</text>')
    svg.append(f'  <text class="tag-r" x="{pbot(W/2+4, -PCB_HY)[0]:.1f}" y="{pbot(W/2+4, -PCB_HY)[1]+4:.1f}">R7 (Y=-3.15)</text>')
    svg.append(f'  <text class="tag-r" x="{pbot(W/2+4, -1)[0]:.1f}" y="{pbot(W/2+4, -1)[1]+4:.1f}">R7 (Y=-0.1)</text>')
    svg.append(f'  <text class="tag-s" x="{pbot(W/2+4, 13)[0]:.1f}" y="{pbot(W/2+4, 13)[1]+4:.1f}">S7 (Y=+1.3)</text>')
    svg.append(f'  <text class="tag-r" x="{pbot(W/2+4, PCB_HY)[0]:.1f}" y="{pbot(W/2+4, PCB_HY)[1]+4:.1f}">R7 (Y=+3.15)</text>')
    svg.append(f'  <text class="tag-s" x="{pbot(-W/2-66, -24)[0]:.1f}" y="{pbot(-W/2-66, -24)[1]:.1f}">S6 3.7cm×2</text>')
    svg.append(f'  <text class="dim" x="828" y="818">4颗金色圆点 = 焊在前后两根 R7 上的 M3 黄铜螺母（孔距严格 7.1×6.3cm 对齐主板）</text>')

    svg.append('</svg>')

    out_path = os.path.join(HERE, "copper_rod_frame.svg")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(svg))
    print(f"Generated: {out_path}")


if __name__ == "__main__":
    build_svg()
