#!/usr/bin/env python3
"""
MiniBot 20cm 铜棒「少切断、连续弯折」方案工程图生成器
生成 bent_20cm_rods_blueprint.svg：
  - 左侧：3D 等轴测总装图（同色 = 同一根 20cm 铜棒连续弯折成型，标出弯折点与角度）
  - 右侧：每根 20cm 铜棒的「记号笔打点刻度尺 + 弯折角度示意」（照着点几个点直接弯！）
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
PCB_HY = 31.5
MIC_CY, MIC_R = 7.0, 28.0


def front_y(z):
    return -L / 2.0 if z <= Z_WAIST else -L / 2.0 + (z - Z_WAIST) * (14.0 / 52.0)


def build_svg():
    svg = []
    svg.append('<?xml version="1.0" encoding="UTF-8"?>')
    svg.append('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1380 920" width="1380" height="920">')
    svg.append('''  <defs>
    <style>
      .bg { fill: #0d121a; }
      .panel { fill: #141b26; stroke: #263347; stroke-width: 1.5; rx: 10; }
      .title { fill: #f4f7fb; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 20px; font-weight: bold; }
      .subtitle { fill: #98aec8; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 13px; }
      .ptitle { fill: #f2b47e; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 15px; font-weight: bold; }
      .txt { fill: #d4dfec; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 12px; }
      .small { fill: #9cb0c7; font-family: "Microsoft YaHei", "Segoe UI", sans-serif; font-size: 11px; }
      .mono { fill: #e6edf3; font-family: "Consolas", "Microsoft YaHei", monospace; font-size: 11.5px; font-weight: bold; }
      .bend-dot { fill: #ffffff; stroke: #0d121a; stroke-width: 1.6; }
      .leader { stroke: #6a829e; stroke-width: 1; stroke-dasharray: 2,2; fill: none; }
      .ruler-bg { fill: #1d2736; stroke: #33455e; stroke-width: 1; rx: 3; }
      .waste { fill: rgba(255,255,255,0.08); stroke: #5a6d85; stroke-dasharray: 3,2; }
    </style>
  </defs>''')

    svg.append('  <rect class="bg" x="0" y="0" width="1380" height="920"/>')
    svg.append('  <text class="title" x="26" y="36">MiniBot 20 cm 铜棒「整根连续弯折」省焊点方案（总计仅需 14 根 20 cm 铜棒）</text>')
    svg.append('  <text class="subtitle" x="26" y="58">同一种颜色 = 同一根 20 cm 铜棒连续弯折成型（白圆点 = 弯折点，无需切断）| 焊点数量减少 60%，自带 90°/15° 垂直刚度</text>')

    # Two big panels
    svg.append('  <rect class="panel" x="24" y="74" width="700" height="824"/>')
    svg.append('  <text class="ptitle" x="42" y="102">① 3D 连续弯折结构总装图（按颜色区分每根 20 cm 铜棒）</text>')

    svg.append('  <rect class="panel" x="744" y="74" width="612" height="824"/>')
    svg.append('  <text class="ptitle" x="762" y="102">② 20 cm 铜棒打点弯折刻度表（照刻度用记号笔画点，尖嘴钳一折成型）</text>')

    # ==========================================================
    # PANEL 1: 3D COLOR-CODED BENT RODS
    # ==========================================================
    ox, oy = 374.0, 680.0
    sc = 4.65
    az = math.radians(33.0)
    el = math.radians(21.0)

    def p3d(x, y, z):
        xr = x * math.cos(az) + y * math.sin(az)
        yr = -x * math.sin(az) + y * math.cos(az)
        return (ox + xr * sc, oy - (z * math.cos(el) - yr * math.sin(el)) * sc)

    def draw_poly3d(pts, color, width=4.6, dashed=False, mark_bends=True):
        proj = [p3d(*p) for p in pts]
        pstr = " ".join(f"{x:.1f},{y:.1f}" for x, y in proj)
        dash = ' stroke-dasharray="6,4"' if dashed else ''
        # dark casing for depth
        svg.append(f'  <polyline points="{pstr}" fill="none" stroke="#0b0f15" stroke-width="{width+2.2}" stroke-linecap="round" stroke-linejoin="round"{dash}/>')
        svg.append(f'  <polyline points="{pstr}" fill="none" stroke="{color}" stroke-width="{width}" stroke-linecap="round" stroke-linejoin="round"{dash}/>')
        if mark_bends and len(proj) > 2:
            for x, y in proj[1:-1]:
                svg.append(f'  <circle class="bend-dot" cx="{x:.1f}" cy="{y:.1f}" r="4.2"/>')

    # Colors per bent group (strictly 1 rod per edge, ZERO overlap!)
    COL = {
        'B1': '#ff6b4a',  # 橙红：侧上拱（前斜+顶纵+后通柱）
        'B2': '#ffb020',  # 琥珀：侧下C框（底纵+前下+腰纵）
        'B3': '#ffe047',  # 亮黄：顶前梁+遮阳帽檐一体环
        'B4': '#3ba7ff',  # 天蓝：中梁+喇叭左右对称L形（各6.45cm）
        'B5': '#2ee6e6',  # 青色：顶部麦阵环+前双脚
        'B6': '#ff77c8',  # 粉紫：OV2640一笔眼镜框
        'C6': '#a8b7c9',  # 银灰：履带斜撑 + 麦阵后双脚
        'C':  '#6b7d94',  # 钢灰：10根8.4cm独立直横梁（5根20cm棒各切1刀）
    }

    # 1. Straight cut crossbars C1-C5 (10x 8.4cm, strictly 1 rod per edge)
    c_bars = [
        [(-W/2, -L/2, 0), (W/2, -L/2, 0)],            # 底前
        [(-W/2,  L/2, 0), (W/2,  L/2, 0)],            # 底后
        [(-W/2, -L/2, Z_WAIST), (W/2, -L/2, Z_WAIST)],# 腰前
        [(-W/2,  L/2, Z_WAIST), (W/2,  L/2, Z_WAIST)],# 腰后
        [(-W/2,  L/2, Z_TOP), (W/2,  L/2, Z_TOP)],    # 顶后
        [(-W/2, -PCB_HY, 0), (W/2, -PCB_HY, 0)],      # 前PCB梁
        [(-W/2,  PCB_HY, 0), (W/2,  PCB_HY, 0)],      # 后PCB梁
        [(-W/2,  13.0, 0), (W/2,  13.0, 0)],          # 电池前托
        [(-W/2, front_y(79), 79), (W/2, front_y(79), 79)], # OLED上轨
        [(-W/2, front_y(53), 53), (W/2, front_y(53), 53)], # OLED下轨
    ]
    for bar in c_bars:
        draw_poly3d(bar, COL['C'], width=3.2, dashed=True, mark_bends=False)

    # 2. B4: Left & Right symmetric L-shaped middle beam + speaker rails (6.45cm x 2, ZERO overlap!)
    draw_poly3d([(-W/2, -1.0, 0), (-14.5, -1.0, 0), (-14.5, -L/2, 0)], COL['B4'], width=3.8)
    draw_poly3d([( W/2, -1.0, 0), ( 14.5, -1.0, 0), ( 14.5, -L/2, 0)], COL['B4'], width=3.8)

    # 3. Left Side B1 & B2
    b2_L = [(-W/2, L/2, 0), (-W/2, -L/2, 0), (-W/2, -L/2, Z_WAIST), (-W/2, L/2, Z_WAIST)]
    b1_L = [(-W/2, -L/2, Z_WAIST), (-W/2, Y_TOP_FRONT, Z_TOP), (-W/2, L/2, Z_TOP), (-W/2, L/2, 0)]
    draw_poly3d(b2_L, COL['B2'], width=4.4)
    draw_poly3d(b1_L, COL['B1'], width=4.6)

    # 4. B6: OV2640 single-stroke glasses frame (3.4 + Ø1.7 ring + 3.4 = 12.2cm)
    b6_pts = [(-W/2, front_y(42), 42)]
    for i in range(21):
        ang = math.pi - 2 * math.pi * i / 20
        rx = 8.5 * math.cos(ang)
        dz = 8.5 * math.sin(ang)
        b6_pts.append((rx, front_y(42 + dz), 42 + dz))
    b6_pts.append((W/2, front_y(42), 42))
    draw_poly3d(b6_pts, COL['B6'], width=3.4, mark_bends=False)

    # 5. B3: Top front beam + Visor closed loop (18.4cm)
    b3_pts = [
        (-W/2, Y_TOP_FRONT, Z_TOP), (W/2, Y_TOP_FRONT, Z_TOP),
        (W/2, Y_TOP_FRONT - VISOR_EXT, Z_TOP), (-W/2, Y_TOP_FRONT - VISOR_EXT, Z_TOP),
        (-W/2, Y_TOP_FRONT, Z_TOP)
    ]
    draw_poly3d(b3_pts, COL['B3'], width=4.2)

    # 6. B5: Top ES7210 ring + 2 integral front legs (20.0cm)
    b5_pts = [(-W/2, Y_TOP_FRONT, Z_TOP)]
    for i in range(29):
        ang = math.radians(-135) + 2 * math.pi * i / 28
        b5_pts.append((MIC_R * math.cos(ang), MIC_CY + MIC_R * math.sin(ang), Z_TOP + 2))
    b5_pts.append((W/2, Y_TOP_FRONT, Z_TOP))
    draw_poly3d(b5_pts, COL['B5'], width=3.6, mark_bends=False)

    # 7. Right Side B1, B2 & C6 (foreground)
    b2_R = [(W/2, L/2, 0), (W/2, -L/2, 0), (W/2, -L/2, Z_WAIST), (W/2, L/2, Z_WAIST)]
    b1_R = [(W/2, -L/2, Z_WAIST), (W/2, Y_TOP_FRONT, Z_TOP), (W/2, L/2, Z_TOP), (W/2, L/2, 0)]
    draw_poly3d(b2_R, COL['B2'], width=4.6)
    draw_poly3d(b1_R, COL['B1'], width=4.8)
    draw_poly3d([(W/2, -L/2, 16.7), (W/2, L/2, 1.7)], COL['C6'], width=4.0, mark_bends=False)

    # 3D Callout annotations
    def tag3d(pt, dx, dy, text, col):
        x0, y0 = p3d(*pt)
        x1, y1 = x0 + dx, y0 + dy
        svg.append(f'  <line class="leader" x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}"/>')
        tx = x1 + 4 if dx >= 0 else x1 - len(text) * 7.2
        svg.append(f'  <text font-family="Microsoft YaHei, sans-serif" font-size="12" font-weight="bold" fill="{col}" x="{tx:.1f}" y="{y1+4:.1f}">{text}</text>')

    tag3d((W/2, L/2, 54), 48, -10, "B1 侧上拱 (19.8cm整根不切)", COL['B1'])
    tag3d((W/2, 0, 0), 58, 35, "B2 侧下C框 (18.2cm)", COL['B2'])
    tag3d((0, Y_TOP_FRONT - VISOR_EXT, Z_TOP), -110, -45, "B3 顶前梁+帽檐闭环 (18.4cm)", COL['B3'])
    tag3d((0, MIC_CY + MIC_R, Z_TOP + 2), 35, -48, "B5 麦阵圆环+前脚 (20cm整根)", COL['B5'])
    tag3d((0, front_y(42), 42), -145, 22, "B6 镜头一笔眼镜框 (12.2cm)", COL['B6'])
    tag3d((14.5, -20, 0), -115, 72, "B4 左右对称L形喇叭+中梁 (6.45cm×2)", COL['B4'])
    tag3d((W/2, 16, 6), 65, 12, "C6 履带斜撑 (7.8cm×2)", COL['C6'])

    svg.append('  <text class="small" x="42" y="848">● 白色圆点 = 铜棒连续弯折角（全车严格每段仅 1 根铜棒，100% 零重叠！）</text>')
    svg.append('  <text class="small" x="42" y="870">● 灰色虚线 = 5 根 20cm 铜棒各切 1 刀得到的 10 根 8.4cm 独立直横梁（C1~C5）</text>')

    # ==========================================================
    # PANEL 2: 20cm RULER BENDING CARDS
    # ==========================================================
    cards = [
        ("B1 × 2根", "侧框上拱（前斜5.4 + 顶纵6.2 + 后通柱8.2）", COL['B1'],
         [(5.4, "75°"), (6.2, "90°"), (8.2, "")], "总19.8cm · 零切割！"),
        ("B2 × 2根", "侧框下C框（底纵7.6 + 前下3.0 + 腰纵7.6）", COL['B2'],
         [(7.6, "90°"), (3.0, "90°"), (7.6, "")], "总18.2cm · 剪去1.8cm"),
        ("B3 × 1根", "顶前梁+遮阳帽檐一体闭环（8.4+0.8+8.4+0.8）", COL['B3'],
         [(8.4, "90°"), (0.8, "90°"), (8.4, "90°"), (0.8, "")], "总18.4cm · 1个焊口"),
        ("B4 × 1根", "切2个对称L形：中梁2.75 + 喇叭纵杆3.7（×2）", COL['B4'],
         [(2.75, "90°"), (3.7, "✂"), (2.75, "90°"), (3.7, "")], "总12.9cm · 零重叠"),
        ("B5 × 1根", "顶部ES7210圆环+前双脚（1.2 + Ø5.6环 + 1.2）", COL['B5'],
         [(1.2, "弯圆"), (17.6, "弯直"), (1.2, "")], "总20.0cm · 零切割！"),
        ("B6 × 1根", "OV2640镜头一笔眼镜框（3.4 + Ø1.7环 + 3.4）", COL['B6'],
         [(3.4, "绕笔1圈"), (5.4, "伸直"), (3.4, "")], "总12.2cm · 免焊圆环"),
        ("C6 × 1根", "履带斜撑7.8×2 + 麦阵后双脚2.2×2（切3刀）", COL['C6'],
         [(7.8, "✂"), (7.8, "✂"), (2.2, "✂"), (2.2, "")], "总20.0cm · 0废料！"),
        ("C1~C5 × 5根", "10根8.4cm独立直横梁（每根20cm切1刀得2根）", COL['C'],
         [(8.4, "✂"), (8.4, "")], "含OLED上下轨/PCB梁/电池托"),
    ]

    rx0 = 768.0
    rw = 540.0  # 20cm -> 540px => 27 px/cm
    px_per_cm = rw / 20.0
    y_cur = 128.0
    row_h = 74.0

    for code, desc, col, segs, note in cards:
        svg.append(f'  <text class="mono" x="{rx0:.0f}" y="{y_cur:.0f}" fill="{col}">{code}</text>')
        svg.append(f'  <text class="txt" x="{rx0+96:.0f}" y="{y_cur:.0f}">{desc}</text>')
        svg.append(f'  <text class="small" x="{rx0+415:.0f}" y="{y_cur:.0f}" fill="#76c7ff">{note}</text>')

        # 20cm full rod background bar
        by = y_cur + 10
        bh = 20
        svg.append(f'  <rect class="ruler-bg" x="{rx0:.0f}" y="{by:.0f}" width="{rw:.0f}" height="{bh:.0f}"/>')

        acc = 0.0
        for slen, bend_lbl in segs:
            sx = rx0 + acc * px_per_cm
            sw = slen * px_per_cm
            svg.append(f'  <rect x="{sx:.1f}" y="{by+2:.0f}" width="{sw:.1f}" height="{bh-4:.0f}" fill="{col}" fill-opacity="0.78" rx="2"/>')
            # Segment length text inside bar
            if sw >= 28:
                svg.append(f'  <text font-family="Consolas, sans-serif" font-size="10.5" font-weight="bold" fill="#0b1017" text-anchor="middle" x="{sx+sw/2:.1f}" y="{by+14:.0f}">{slen}</text>')
            acc += slen
            if bend_lbl:
                bx = rx0 + acc * px_per_cm
                is_cut = (bend_lbl == "✂")
                svg.append(f'  <line x1="{bx:.1f}" y1="{by-2:.0f}" x2="{bx:.1f}" y2="{by+bh+2:.0f}" stroke="{"#ff5555" if is_cut else "#ffffff"}" stroke-width="2"/>')
                svg.append(f'  <text font-family="Consolas, Microsoft YaHei, sans-serif" font-size="10" fill="{"#ff7b72" if is_cut else "#ffe082"}" text-anchor="middle" x="{bx:.1f}" y="{by+bh+13:.0f}">{bend_lbl}({acc:.1f})</text>')

        # Remaining unused tail (if < 20cm)
        if acc < 19.95:
            wx = rx0 + acc * px_per_cm
            ww = (20.0 - acc) * px_per_cm
            svg.append(f'  <rect class="waste" x="{wx:.1f}" y="{by+2:.0f}" width="{ww:.1f}" height="{bh-4:.0f}"/>')
            if ww >= 26:
                svg.append(f'  <text font-family="Consolas, sans-serif" font-size="9.5" fill="#7c90a8" text-anchor="middle" x="{wx+ww/2:.1f}" y="{by+13:.0f}">余{20-acc:.1f}</text>')

        y_cur += row_h

    # Bottom ruler scale 0..20 cm
    sy = y_cur + 4
    svg.append(f'  <line x1="{rx0:.0f}" y1="{sy:.0f}" x2="{rx0+rw:.0f}" y2="{sy:.0f}" stroke="#5c728c" stroke-width="1.2"/>')
    for cm in range(0, 21, 2):
        tx = rx0 + cm * px_per_cm
        svg.append(f'  <line x1="{tx:.1f}" y1="{sy-4:.0f}" x2="{tx:.1f}" y2="{sy+4:.0f}" stroke="#5c728c" stroke-width="1.2"/>')
        svg.append(f'  <text class="small" text-anchor="middle" x="{tx:.1f}" y="{sy+16:.0f}">{cm}cm</text>')

    svg.append('</svg>')

    out_path = os.path.join(HERE, "bent_20cm_rods_blueprint.svg")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(svg))
    print(f"Generated: {out_path}")


if __name__ == "__main__":
    build_svg()
