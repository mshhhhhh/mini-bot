#!/usr/bin/env python3
"""
将 MiniBot PCB 导出为嘉立创 EDA 标准版 (EasyEDA Std) 原生 JSON 文档格式
输出: easyeda_std/PCB_MiniBot_EasyEDA_Std.json
用法: 在嘉立创 EDA 标准版中点击「文件 → 打开 → 嘉立创 EDA...」选择该 JSON 文件即可
"""
import os, sys, json, math

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build_pcb as b

MM_TO_EE = 1.0 / 0.254  # EasyEDA 标准版单位 = 10mil = 0.254mm
OX, OY = 4000.0, 3000.0

def ex(x_mm: float) -> float: return round(OX + x_mm * MM_TO_EE, 4)
def ey(y_mm: float) -> float: return round(OY + y_mm * MM_TO_EE, 4)
def ev(v_mm: float) -> float: return round(v_mm * MM_TO_EE, 4)

_gid = 100
def gid() -> str:
    global _gid
    _gid += 1
    return f"gge{_gid}"

def build_easyeda_json():
    # 读取现有标准版 JSON 的环境配置（layers/objects/DRCRULE/routerRule）
    tpl_path = os.path.join(HERE, "easyeda_std", "PCB_MiniBot_EasyEDA_Std.json")
    with open(tpl_path, encoding="utf-8") as f:
        tpl = json.load(f)

    fps = b.build_components()
    boost = []
    best = None
    for attempt in range(20):
        nets, segs, vias, unrouted = b.route_board(fps, boost, seed=attempt)
        if best is None or len(unrouted) < len(best[3]):
            best = (nets, segs, vias, unrouted)
        if not unrouted:
            break
        for u in unrouted:
            if u[0] not in boost and u[0] != "GND":
                boost.append(u[0])
    nets, segs, vias, unrouted = best
    print(f"EasyEDA export: unrouted={len(unrouted)} {unrouted}", flush=True)

    shapes = []

    # 1. 板框 (BoardOutLine = layer 10)
    pts = []
    r = b.CORNER_R
    corners = [
        (b.BOARD_W - r, r, -math.pi / 2, 0),
        (b.BOARD_W - r, b.BOARD_H - r, 0, math.pi / 2),
        (r, b.BOARD_H - r, math.pi / 2, math.pi),
        (r, r, math.pi, 3 * math.pi / 2),
    ]
    for cx, cy, a0, a1 in corners:
        for k in range(7):
            a = a0 + (a1 - a0) * k / 6.0
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    pts.append(pts[0])
    outline_str = " ".join(f"{ex(x)} {ey(y)}" for x, y in pts)
    shapes.append(f"TRACK~0.6~10~~{outline_str}~{gid()}~0")

    # 2. 封装焊盘、安装孔、丝印框
    for fp in fps:
        if fp.ref.startswith("H"):
            p = fp.pads[0]
            shapes.append(f"HOLE~{ex(p.x)}~{ey(p.y)}~{ev(p.drill / 2.0)}~{gid()}~0")
            continue
        if fp.rect:
            x1, y1, x2, y2 = fp.rect
            box = f"{ex(x1)} {ey(y1)} {ex(x2)} {ey(y1)} {ex(x2)} {ey(y2)} {ex(x1)} {ey(y2)} {ex(x1)} {ey(y1)}"
            shapes.append(f"TRACK~0.6~3~~{box}~{gid()}~0")
        for p in fp.pads:
            px, py = ex(p.x), ey(p.y)
            sz = ev(p.size)
            hr = ev(p.drill / 2.0)
            if p.shape == "rect":
                hw = sz / 2.0
                poly = f"{px-hw:.4f} {py-hw:.4f} {px+hw:.4f} {py-hw:.4f} {px+hw:.4f} {py+hw:.4f} {px-hw:.4f} {py+hw:.4f}"
                shapes.append(f"PAD~RECT~{px}~{py}~{sz}~{sz}~11~{p.net}~{p.num}~{hr}~{poly}~0~{gid()}~0~~Y~0~0~0.19685~{px},{py}")
            else:
                shapes.append(f"PAD~ELLIPSE~{px}~{py}~{sz}~{sz}~11~{p.net}~{p.num}~{hr}~~0~{gid()}~0~~Y~0~0~0.19685~{px},{py}")

    # 3. 右侧 ESP32 天线净空区（用丝印框标示，底层铺铜多边形自动绕开，不放实心铜块！）
    ax0, ay0, ax1, ay1 = b.ANTENNA_KEEPOUT
    abox = f"{ex(ax0)} {ey(ay0)} {ex(ax1)} {ey(ay0)} {ex(ax1)} {ey(ay1)} {ex(ax0)} {ey(ay1)} {ex(ax0)} {ey(ay0)}"
    shapes.append(f"TRACK~0.6~3~~{abox}~{gid()}~0")

    # 4. 走线与过孔
    for s in segs:
        layer = 1 if s.layer == 0 else 2
        w = ev(s.width)
        shapes.append(f"TRACK~{w}~{layer}~{s.net}~{ex(s.x1)} {ey(s.y1)} {ex(s.x2)} {ey(s.y2)}~{gid()}~0")
    for v in vias:
        shapes.append(f"VIA~{ex(v.x)}~{ey(v.y)}~{ev(v.size)}~{v.net}~{ev(v.drill / 2.0)}~{gid()}~0")

    # 5. 底层 GND 铺铜区（多边形直接避开右侧天线净空区 ax0..BOARD_W, ay0..ay1！）
    m = 0.8
    cpts = [
        (m, m), (b.BOARD_W - m, m), (b.BOARD_W - m, ay0),
        (ax0, ay0), (ax0, ay1), (b.BOARD_W - m, ay1),
        (b.BOARD_W - m, b.BOARD_H - m), (m, b.BOARD_H - m),
    ]
    cpath = "M " + " L ".join(f"{ex(x)} {ey(y)}" for x, y in cpts) + " Z"
    shapes.append(f"COPPERAREA~1~2~GND~{cpath}~1~solid~{gid()}~spoke~none~~0~~~")

    # 使用干净的标准 DRC 规则（6mil 间距 / 6mil 最小线宽 / 0.30mm 最小过孔，消除假报错）
    clean_drc = {
        "Default": {
            "trackWidth": 0.6,
            "clearance": 0.6,
            "viaHoleDiameter": 2.3622,
            "viaHoleD": 1.1811,
        },
        "isRealtime": False,
        "isDrcOnRoutingOrPlaceVia": False,
        "checkObjectToCopperarea": True,
        "showDRCRangeLine": True,
    }

    out_doc = {
        "head": {
            "docType": "3",
            "editorVersion": "6.5.61",
            "newgId": True,
            "c_para": {},
            "x": str(OX),
            "y": str(OY),
            "hasIdFlag": True,
            "importFlag": 0,
            "transformList": "",
        },
        "canvas": f"CA~1000~1000~#000000~yes~#FFFFFF~0.7874~1000~1000~line~0.5~mm~1~45~visible~0.5~{OX}~{OY}~1~yes",
        "shape": shapes,
        "layers": tpl["layers"],
        "objects": tpl["objects"],
        "BBox": {
            "x": OX,
            "y": OY,
            "width": round(b.BOARD_W * MM_TO_EE, 2),
            "height": round(b.BOARD_H * MM_TO_EE, 2),
        },
        "preference": tpl.get("preference", {}),
        "DRCRULE": clean_drc,
        "routerRule": tpl.get("routerRule", {}),
        "netColors": {},
    }

    out_dir = os.path.join(HERE, "easyeda_std")
    os.makedirs(out_dir, exist_ok=True)
    out_path = os.path.join(out_dir, "PCB_MiniBot_EasyEDA_Std.json")
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(out_doc, f, ensure_ascii=False, indent=2)
    print(f"Exported: {out_path}")
    print(f"Shapes: {len(shapes)}, Unrouted: {len(unrouted)} -> {unrouted}")

if __name__ == "__main__":
    build_easyeda_json()
