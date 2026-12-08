#!/usr/bin/env python3
"""
MiniBot ESP32-S3 N16R8 紧凑型 2 层扩展底板生成器
输出:
  1. kicad/MiniBot.kicad_pro, MiniBot.kicad_sch, MiniBot.kicad_pcb (KiCad 8 标准格式，立创EDA专业版可直接导入)
  2. gerber/MiniBot_JLCPCB_Gerber.zip (嘉立创可直接下单的标准 RS-274X + Excellon 钻孔文件)
  3. preview/top_assembly.svg & bottom_copper.svg (高清可视化检查图)
"""
import os, math, heapq, uuid, zipfile, random
from dataclasses import dataclass, field
from typing import List, Tuple, Dict, Set, Optional

OUT_DIR = os.path.dirname(os.path.abspath(__file__))
BOARD_W = 78.0
BOARD_H = 70.0
CORNER_R = 2.5

# 天线净空区（右侧 ESP32 天线正下方禁止走线和铺铜）
ANTENNA_KEEPOUT = (63.8, 42.0, 71.5, 64.5)

@dataclass
class Pad:
    ref: str
    num: str
    x: float
    y: float
    drill: float
    size: float
    net: str
    shape: str = "circle"  # circle or rect
    label: str = ""

@dataclass
class Footprint:
    ref: str
    value: str
    desc: str
    x: float
    y: float
    pads: List[Pad] = field(default_factory=list)
    rect: Optional[Tuple[float, float, float, float]] = None  # silkscreen box (x1,y1,x2,y2)
    text_pos: Optional[Tuple[float, float]] = None

@dataclass
class Segment:
    x1: float
    y1: float
    x2: float
    y2: float
    width: float
    layer: int  # 0=F.Cu, 1=B.Cu
    net: str

@dataclass
class Via:
    x: float
    y: float
    drill: float
    size: float
    net: str

def build_components() -> List[Footprint]:
    fps: List[Footprint] = []

    # 1. 四角 M3 安装孔 (Ø3.2mm NPTH)
    for i, (hx, hy) in enumerate([(3.5, 3.5), (74.5, 3.5), (3.5, 66.5), (74.5, 66.5)], 1):
        fp = Footprint(f"H{i}", "M3_Hole", "M3 Mounting Hole", hx, hy)
        fp.pads.append(Pad(f"H{i}", "1", hx, hy, 3.2, 5.4, "", "circle"))
        fps.append(fp)

    # 2. U1: YD-ESP32-S3 N16R8 (2x22P, 2.54mm pitch, row spacing 25.40mm)
    # 排针 X = 9.0 + k*2.54 (k=0..21 -> 9.0..62.34), 上排 Y=41.0, 下排 Y=66.4
    u1_top = [
        ("GND", "GND"), ("5Vin", "5V"), ("14", "MOT_R2"), ("13", "CAM_PCLK"),
        ("12", "CAM_D4"), ("11", "CAM_D0"), ("10", "CAM_D3"), ("9", "CAM_D1"),
        ("46", "SPK_DIN"), ("3", "SPK_BCLK"), ("8", "CAM_D2"), ("18", "CAM_D5"),
        ("17", "CAM_D6"), ("16", "CAM_D7"), ("15", "MOT_L2"), ("7", "CAM_HREF"),
        ("6", "CAM_VSYNC"), ("5", "CAM_SCL"), ("4", "CAM_SDA"), ("RST", ""),
        ("3V3", "3V3"), ("3V3", "3V3"),
    ]
    u1_bot = [
        ("GND", "GND"), ("GND", "GND"), ("19", ""), ("20", ""),
        ("21", "MOT_R1"), ("47", "MOT_L1"), ("48", ""), ("45", "SPK_LRC"),
        ("0", ""), ("35", ""), ("36", ""), ("37", ""),
        ("38", "MIC_MCLK"), ("39", "MIC_SCLK"), ("40", "MIC_LRCK"), ("41", "I2C_SDA"),
        ("42", "I2C_SCL"), ("2", "MIC_DOUT"), ("1", "MIC_LED"), ("RX", ""),
        ("TX", ""), ("GND", "GND"),
    ]
    u1 = Footprint("U1", "YD-ESP32-S3-N16R8", "ESP32-S3 Dev Board 2x22P", 35.67, 53.7,
                   rect=(7.1, 39.7, 70.5, 67.7), text_pos=(35.67, 53.7))
    for k, (lbl, net) in enumerate(u1_top):
        u1.pads.append(Pad("U1", str(k + 1), 9.0 + k * 2.54, 41.0, 0.95, 1.40, net,
                           "rect" if k == 0 else "circle", lbl))
    for k, (lbl, net) in enumerate(u1_bot):
        u1.pads.append(Pad("U1", str(k + 23), 9.0 + k * 2.54, 66.4, 0.95, 1.40, net, "circle", lbl))
    fps.append(u1)

    # 3. U2: DRV8833 红色电机驱动板 (21x18mm, 2x8P, row spacing 15.24mm)
    u2_top = [("VM", "5V"), ("NC", ""), ("GND", "GND"), ("AO1", "ML_1"),
              ("AO2", "ML_2"), ("BO2", "MR_2"), ("BO1", "MR_1"), ("GND", "GND")]
    u2_bot = [("NC", ""), ("AIN2", "MOT_L2"), ("AIN1", "MOT_L1"), ("STBY", "3V3"),
              ("BIN1", "MOT_R1"), ("BIN2", "MOT_R2"), ("NC", ""), ("GND", "GND")]
    u2 = Footprint("U2", "DRV8833_Red", "DRV8833 Motor Driver 2x8P", 19.89, 26.62,
                   rect=(9.4, 17.6, 30.4, 35.6), text_pos=(19.9, 26.6))
    for k, (lbl, net) in enumerate(u2_top):
        u2.pads.append(Pad("U2", str(k + 1), 11.0 + k * 2.54, 19.0, 0.95, 1.40, net,
                           "rect" if k == 0 else "circle", lbl))
    for k, (lbl, net) in enumerate(u2_bot):
        u2.pads.append(Pad("U2", str(k + 9), 11.0 + k * 2.54, 34.24, 0.95, 1.40, net, "circle", lbl))
    fps.append(u2)

    # 4. U3: 鹿小班 MAX98357 功放一体板 (24x13mm, 1x8P)
    u3_pins = [("SD", ""), ("SCK", ""), ("WS", ""), ("DIN", "SPK_DIN"),
               ("BCLK", "SPK_BCLK"), ("LRCLK", "SPK_LRC"), ("GND", "GND"), ("VCC", "5V")]
    u3 = Footprint("U3", "MAX98357_Luxiaoban", "MAX98357 Amp 1x8P", 44.0, 28.5,
                   rect=(32.0, 22.0, 56.0, 35.0), text_pos=(44.0, 27.5))
    for k, (lbl, net) in enumerate(u3_pins):
        u3.pads.append(Pad("U3", str(k + 1), 35.11 + k * 2.54, 33.5, 0.95, 1.40, net,
                           "rect" if k == 7 else "circle", lbl))
    fps.append(u3)

    # 5. U4: 3.7V升5V 2.4A 充放电模块 (26x19mm 竖放, Type-C 朝右 X=77.5)
    u4 = Footprint("U4", "Boost5V_2.4A", "3.7V to 5V 2.4A Charger/Boost", 68.0, 23.5,
                   rect=(58.5, 10.5, 77.5, 36.5), text_pos=(68.0, 23.5))
    u4.pads.append(Pad("U4", "1", 60.5, 12.5, 1.6, 3.0, "BAT_SW", "rect", "B+"))
    u4.pads.append(Pad("U4", "2", 60.5, 29.5, 1.6, 3.0, "GND", "circle", "B-"))
    u4.pads.append(Pad("U4", "3", 75.5, 12.5, 1.6, 3.0, "GND", "circle", "GND"))
    u4.pads.append(Pad("U4", "4", 75.5, 34.5, 1.6, 3.0, "5V", "rect", "5V"))
    fps.append(u4)

    # 6. J1: OLED 1x4P (顶边左侧: GND, VCC, SCL, SDA)
    j1 = Footprint("J1", "OLED_4P", "0.96 OLED I2C Header 1x4P", 11.31, 8.5,
                   rect=(6.2, 7.2, 16.4, 9.8), text_pos=(11.3, 12.0))
    for k, (lbl, net) in enumerate([("GND", "GND"), ("3V3", "3V3"), ("SCL", "I2C_SCL"), ("SDA", "I2C_SDA")]):
        j1.pads.append(Pad("J1", str(k + 1), 7.5 + k * 2.54, 8.5, 0.95, 1.40, net,
                           "rect" if k == 0 else "circle", lbl))
    fps.append(j1)

    # 7. J2: ES7210 四麦模块 2x5P (顶边中左，与实拍图完全同序)
    j2 = Footprint("J2", "ES7210_2x5P", "ES7210 4-Mic Array 2x5P", 23.08, 9.27,
                   rect=(16.7, 6.7, 29.4, 11.8), text_pos=(23.08, 13.5))
    j2_top = [("MCLK", "MIC_MCLK"), ("SCLK", "MIC_SCLK"), ("LRCK", "MIC_LRCK"), ("3V3", "3V3"), ("GND", "GND")]
    j2_bot = [("LED", "MIC_LED"), ("SCL", "I2C_SCL"), ("SDA", "I2C_SDA"), ("INT", ""), ("DOUT", "MIC_DOUT")]
    for k, (lbl, net) in enumerate(j2_top):
        j2.pads.append(Pad("J2", str(k + 1), 18.0 + k * 2.54, 8.0, 0.95, 1.40, net,
                           "rect" if k == 0 else "circle", lbl))
    for k, (lbl, net) in enumerate(j2_bot):
        j2.pads.append(Pad("J2", str(k + 6), 18.0 + k * 2.54, 10.54, 0.95, 1.40, net, "circle", lbl))
    fps.append(j2)

    # 8. J3: OV2640 摄像头 2x9P (顶边中右，与实拍图完全同序，无 XCLK)
    j3 = Footprint("J3", "OV2640_2x9P", "OV2640 Camera 2x9P (No XCLK)", 44.66, 9.27,
                   rect=(33.2, 6.7, 56.1, 11.8), text_pos=(44.66, 13.5))
    j3_top = [("GND", "GND"), ("SCL", "CAM_SCL"), ("SDA", "CAM_SDA"), ("D0", "CAM_D0"),
              ("D2", "CAM_D2"), ("D4", "CAM_D4"), ("D6", "CAM_D6"), ("PCLK", "CAM_PCLK"), ("PWDN", "GND")]
    j3_bot = [("3V3", "3V3"), ("VSYNC", "CAM_VSYNC"), ("HREF", "CAM_HREF"), ("RST", "3V3"),
              ("D1", "CAM_D1"), ("D3", "CAM_D3"), ("D5", "CAM_D5"), ("D7", "CAM_D7"), ("NC", "")]
    for k, (lbl, net) in enumerate(j3_top):
        j3.pads.append(Pad("J3", str(2 * k + 1), 34.5 + k * 2.54, 8.0, 0.95, 1.40, net,
                           "rect" if k == 0 else "circle", lbl))
    for k, (lbl, net) in enumerate(j3_bot):
        j3.pads.append(Pad("J3", str(2 * k + 2), 34.5 + k * 2.54, 10.54, 0.95, 1.40, net, "circle", lbl))
    fps.append(j3)

    # 9. J4 / J5: 左右 N20 电机接口 (2P 2.54mm, 左侧边缘)
    j4 = Footprint("J4", "Motor_L", "Left N20 Motor 2P", 4.0, 21.27,
                   rect=(2.2, 18.2, 5.8, 24.3), text_pos=(4.0, 16.8))
    j4.pads.append(Pad("J4", "1", 4.0, 20.0, 1.0, 1.8, "ML_1", "rect", "L+"))
    j4.pads.append(Pad("J4", "2", 4.0, 22.54, 1.0, 1.8, "ML_2", "circle", "L-"))
    fps.append(j4)

    j5 = Footprint("J5", "Motor_R", "Right N20 Motor 2P", 4.0, 29.27,
                   rect=(2.2, 26.2, 5.8, 32.3), text_pos=(4.0, 34.0))
    j5.pads.append(Pad("J5", "1", 4.0, 28.0, 1.0, 1.8, "MR_1", "rect", "R+"))
    j5.pads.append(Pad("J5", "2", 4.0, 30.54, 1.0, 1.8, "MR_2", "circle", "R-"))
    fps.append(j5)

    # 10. J6: 18650 电池座 PH2.0-2P
    j6 = Footprint("J6", "BAT_PH2.0", "18650 Battery PH2.0-2P", 74.5, 44.0,
                   rect=(72.0, 41.0, 77.0, 47.0), text_pos=(74.5, 39.8))
    j6.pads.append(Pad("J6", "1", 74.5, 43.0, 0.9, 1.45, "BAT+", "rect", "+"))
    j6.pads.append(Pad("J6", "2", 74.5, 45.0, 0.9, 1.45, "GND", "circle", "-"))
    fps.append(j6)

    # 11. SW1: 拨动电源总开关 SS12D00G3 (3P 2.54mm，右边缘)
    sw1 = Footprint("SW1", "PWR_SW", "Power Slide Switch SS12D00G3", 74.5, 54.0,
                    rect=(72.2, 49.8, 76.8, 58.2), text_pos=(74.5, 59.6))
    sw1.pads.append(Pad("SW1", "1", 74.5, 51.46, 1.0, 1.7, "BAT_SW", "rect", "OUT"))
    sw1.pads.append(Pad("SW1", "2", 74.5, 54.0, 1.0, 1.7, "BAT+", "circle", "IN"))
    sw1.pads.append(Pad("SW1", "3", 74.5, 56.54, 1.0, 1.7, "", "circle", "NC"))
    fps.append(sw1)

    # 12. 预留直插滤波电容与上拉电阻（ESP32 排母下方空闲区）
    c1 = Footprint("C1", "470uF_Opt", "5V Main Filter Cap (Optional)", 16.0, 49.0,
                   rect=(12.0, 45.0, 20.0, 53.0), text_pos=(16.0, 44.2))
    c1.pads.append(Pad("C1", "1", 14.25, 49.0, 1.0, 1.8, "5V", "rect", "+"))
    c1.pads.append(Pad("C1", "2", 17.75, 49.0, 1.0, 1.8, "GND", "circle", "-"))
    fps.append(c1)

    c2 = Footprint("C2", "220uF_Opt", "VM Motor Filter Cap (Optional)", 16.0, 58.0,
                   rect=(12.5, 54.5, 19.5, 61.5), text_pos=(16.0, 62.4))
    c2.pads.append(Pad("C2", "1", 14.73, 58.0, 1.0, 1.8, "5V", "rect", "+"))
    c2.pads.append(Pad("C2", "2", 17.27, 58.0, 1.0, 1.8, "GND", "circle", "-"))
    fps.append(c2)

    c3 = Footprint("C3", "100nF_Opt", "5V Ceramic Cap (Optional)", 26.0, 49.0,
                   rect=(22.5, 47.2, 29.5, 50.8), text_pos=(26.0, 46.2))
    c3.pads.append(Pad("C3", "1", 23.46, 49.0, 0.9, 1.6, "5V", "circle"))
    c3.pads.append(Pad("C3", "2", 28.54, 49.0, 0.9, 1.6, "GND", "circle"))
    fps.append(c3)

    c4 = Footprint("C4", "100nF_Opt", "3.3V Ceramic Cap (Optional)", 26.0, 58.0,
                   rect=(22.5, 56.2, 29.5, 59.8), text_pos=(26.0, 55.2))
    c4.pads.append(Pad("C4", "1", 23.46, 58.0, 0.9, 1.6, "3V3", "circle"))
    c4.pads.append(Pad("C4", "2", 28.54, 58.0, 0.9, 1.6, "GND", "circle"))
    fps.append(c4)

    res_defs = [
        ("R1", "4.7k_Opt", "CAM_SDA Pullup", 54.0, 47.0, "3V3", "CAM_SDA"),
        ("R2", "4.7k_Opt", "CAM_SCL Pullup", 54.0, 51.0, "3V3", "CAM_SCL"),
        ("R3", "4.7k_Opt", "I2C_SDA Pullup", 54.0, 55.0, "3V3", "I2C_SDA"),
        ("R4", "4.7k_Opt", "I2C_SCL Pullup", 54.0, 59.0, "3V3", "I2C_SCL"),
    ]
    for ref, val, desc, rx, ry, n1, n2 in res_defs:
        fp = Footprint(ref, val, desc, rx, ry, rect=(rx - 3.0, ry - 1.2, rx + 3.0, ry + 1.2), text_pos=(rx, ry - 1.9))
        fp.pads.append(Pad(ref, "1", rx - 3.81, ry, 0.9, 1.55, n1, "circle"))
        fp.pads.append(Pad(ref, "2", rx + 3.81, ry, 0.9, 1.55, n2, "circle"))
        fps.append(fp)

    return fps

# ====================== 2-Layer Grid A* Autorouter ======================
GRID = 2.54 / 12.0  # 精确 1/12 排针间距 (0.2117mm): 所有 2.54mm 排针落在整数格，2格=0.22mm净距，5格=排针间正中穿线！
GW = int(round(BOARD_W / GRID)) + 1
GH = int(round(BOARD_H / GRID)) + 1

def to_grid(x: float, y: float) -> Tuple[int, int]:
    return int(round(x / GRID)), int(round(y / GRID))

def from_grid(gx: int, gy: int) -> Tuple[float, float]:
    return gx * GRID, gy * GRID

def mark_disk(occ: bytearray, cx: int, cy: int, r_cells: int):
    r2 = r_cells * r_cells
    x0 = max(0, cx - r_cells); x1 = min(GW - 1, cx + r_cells)
    y0 = max(0, cy - r_cells); y1 = min(GH - 1, cy + r_cells)
    for y in range(y0, y1 + 1):
        dy2 = (y - cy) * (y - cy)
        row = y * GW
        for x in range(x0, x1 + 1):
            if (x - cx) * (x - cx) + dy2 <= r2:
                occ[row + x] = 1

def route_board(fps: List[Footprint], boost_nets: Optional[List[str]] = None, seed: int = 0):
    boost_set = set(boost_nets or [])
    rng = random.Random(seed)
    all_pads: List[Pad] = [p for fp in fps for p in fp.pads]
    nets: Dict[str, List[Pad]] = {}
    for p in all_pads:
        if p.net:
            nets.setdefault(p.net, []).append(p)

    # 线宽策略
    net_width: Dict[str, float] = {}
    for n in nets:
        if n in ("5V", "BAT+", "BAT_SW", "ML_1", "ML_2", "MR_1", "MR_2"):
            net_width[n] = 0.55  # 22mil 大电流线
        elif n == "3V3":
            net_width[n] = 0.35  # 14mil 逻辑电源线
        elif n == "GND":
            net_width[n] = 0.25  # 10mil 地线骨架 (底层全板铺地铜，确保 100% 无孤岛)
        else:
            net_width[n] = 0.20  # 8mil 信号线 (嘉立创最小支持 5mil)

    # 布线顺序：先大电流，再3V3，再J2居中时钟线，再短信号到长信号，最后GND
    jitter = {n: rng.uniform(0, 15.0) if seed > 0 else 0.0 for n in nets}
    def net_priority(n: str):
        if n in boost_set: return (-1, jitter[n])
        if n in ("BAT+", "BAT_SW", "ML_1", "ML_2", "MR_1", "MR_2"): return (0, len(nets[n]))
        if n == "5V": return (1, len(nets[n]))
        if n == "3V3": return (2, len(nets[n]))
        if n == "MIC_LRCK": return (2.5, 0)
        if n == "GND": return (5, len(nets[n]))
        xs = [p.x for p in nets[n]]; ys = [p.y for p in nets[n]]
        return (3, (max(xs) - min(xs)) + (max(ys) - min(ys)) + jitter[n])

    ordered_nets = sorted(nets.keys(), key=net_priority)

    # 每个网格存已占用网络名索引 (0 = 空, -1 = 永久禁区)
    # 2 层: layer 0 (F.Cu), layer 1 (B.Cu)
    net_id = {n: i + 1 for i, n in enumerate(ordered_nets)}
    layer_net = [[-1] * (GW * GH) for _ in range(2)]
    for l in range(2):
        for y in range(GW * GH):
            layer_net[l][y] = 0

    # 板边安全区 (0.8mm) + 天线净空区（额外外扩 0.5mm，避免立创 DRC 报禁止区域间距）
    margin = int(math.ceil(0.9 / GRID))
    ax0, ay0 = to_grid(ANTENNA_KEEPOUT[0] - 0.5, ANTENNA_KEEPOUT[1] - 0.5)
    ax1, ay1 = to_grid(ANTENNA_KEEPOUT[2] + 0.5, ANTENNA_KEEPOUT[3] + 0.5)
    for l in range(2):
        for y in range(GH):
            row = y * GW
            for x in range(GW):
                if x < margin or x >= GW - margin or y < margin or y >= GH - margin:
                    layer_net[l][row + x] = -1
                elif ax0 <= x <= ax1 and ay0 <= y <= ay1:
                    layer_net[l][row + x] = -1

    # 标记所有焊盘 (通孔同时占两层)
    pad_cells: Dict[int, List[Tuple[int, int, float]]] = {}
    for p in all_pads:
        gx, gy = to_grid(p.x, p.y)
        nid = net_id.get(p.net, -1)
        pad_cells.setdefault(nid, []).append((gx, gy, p.size / 2.0))
        r_c = int(math.ceil((p.size / 2.0 + 0.16) / GRID))
        for y in range(max(0, gy - r_c), min(GH, gy + r_c + 1)):
            for x in range(max(0, gx - r_c), min(GW, gx + r_c + 1)):
                if (x - gx) ** 2 + (y - gy) ** 2 <= r_c * r_c:
                    for l in range(2):
                        if layer_net[l][y * GW + x] == 0:
                            layer_net[l][y * GW + x] = nid

    segments: List[Segment] = []
    vias: List[Via] = []
    # 记录每条已布线段占据的像素和实际线宽 (0.01mm 单位)，供后续按真实线宽精确避让！
    trace_owner = [[0] * (GW * GH) for _ in range(2)]
    trace_w100 = [[0] * (GW * GH) for _ in range(2)]
    via_owner = [0] * (GW * GH)

    def build_obstacle(cur_nid: int, width_mm: float):
        """生成当前网络不可通行的两层位图 (按异网真实线宽精确膨胀，保证严格 >= 6.5mil 净距)"""
        obs = [bytearray(GW * GH), bytearray(GW * GH)]
        for l in range(2):
            ln = layer_net[l]
            to = trace_owner[l]
            ob = obs[l]
            for idx in range(GW * GH):
                v = ln[idx]
                if v == -1 or (v > 0 and v != cur_nid):
                    ob[idx] = 1
                tv = to[idx]
                if tv > 0 and tv != cur_nid:
                    ob[idx] = 1
        # 按每条异网走线的真实宽度精确膨胀 (彻底消除粗线旁边 0mil~3.4mil 间距违例)
        for l in range(2):
            to = trace_owner[l]
            tw = trace_w100[l]
            ob = obs[l]
            for y in range(GH):
                row = y * GW
                for x in range(GW):
                    tv = to[row + x]
                    if tv > 0 and tv != cur_nid:
                        other_w = tw[row + x] / 100.0
                        rc = max(2, int(math.ceil((width_mm / 2.0 + other_w / 2.0 + 0.25) / GRID)))
                        mark_disk(ob, x, y, rc)
        # 膨胀其他网络焊盘（含正方形焊盘角尖余量 +0.16mm）
        for p in all_pads:
            nid = net_id.get(p.net, -1)
            if nid == cur_nid:
                continue
            gx, gy = to_grid(p.x, p.y)
            eff_r = (p.size / 2.0) * (1.28 if p.shape == "rect" else 1.0)
            rr = int(math.ceil((eff_r + width_mm / 2.0 + 0.27) / GRID))
            mark_disk(obs[0], gx, gy, rr)
            mark_disk(obs[1], gx, gy, rr)
        # 膨胀异网过孔 (外径 0.80mm -> 半径 0.40mm)
        vr = int(math.ceil((0.40 + width_mm / 2.0 + 0.21) / GRID))
        for y in range(GH):
            row = y * GW
            for x in range(GW):
                vo = via_owner[row + x]
                if vo > 0 and vo != cur_nid:
                    mark_disk(obs[0], x, y, vr)
                    mark_disk(obs[1], x, y, vr)
        for gx, gy, _ in pad_cells.get(cur_nid, []):
            obs[0][gy * GW + gx] = 0
            obs[1][gy * GW + gx] = 0
        return obs

    def build_via_block(cur_nid: int):
        """过孔专用禁区：远离所有异网焊盘/走线，且禁止在同网焊盘周围 1.35mm 内打多余过孔（避免孔到孔 0mil！）"""
        vb = bytearray(GW * GH)
        for p in all_pads:
            gx, gy = to_grid(p.x, p.y)
            nid = net_id.get(p.net, -1)
            if nid == cur_nid:
                # 同网焊盘自身中心允许无过孔换层，但周围 1.35mm 禁打过孔（防止孔距 < 11.8mil）
                rr = int(math.ceil((p.drill / 2.0 + 0.25 + 0.38) / GRID))
                mark_disk(vb, gx, gy, rr)
                vb[gy * GW + gx] = 0  # 焊盘中心本身可用（换层时不生成额外过孔）
            else:
                eff_r = (p.size / 2.0) * (1.25 if p.shape == "rect" else 1.0)
                rr = int(math.ceil((eff_r + 0.40 + 0.22) / GRID))
                mark_disk(vb, gx, gy, rr)
        for l in range(2):
            to = trace_owner[l]
            tw = trace_w100[l]
            for y in range(GH):
                row = y * GW
                for x in range(GW):
                    tv = to[row + x]
                    if tv > 0 and tv != cur_nid:
                        other_w = tw[row + x] / 100.0
                        vtr = int(math.ceil((0.40 + other_w / 2.0 + 0.22) / GRID))
                        mark_disk(vb, x, y, vtr)
        # 禁止与任何已有过孔距离过近 (钻孔中心距 >= 0.50 + 0.35 = 0.85mm)
        vvr = int(math.ceil(0.95 / GRID))
        for y in range(GH):
            row = y * GW
            for x in range(GW):
                if via_owner[row + x] > 0:
                    mark_disk(vb, x, y, vvr)
        return vb

    def astar(obs, via_blk, starts: Set[Tuple[int, int, int]], goals: Set[Tuple[int, int, int]], cur_nid: int):
        # 4方向 + 换层 (过孔)
        goal_list = list(goals)
        gx_avg = sum(g[0] for g in goal_list) / len(goal_list)
        gy_avg = sum(g[1] for g in goal_list) / len(goal_list)

        pq = []
        dist = {}
        parent = {}
        for s in starts:
            h = abs(s[0] - gx_avg) + abs(s[1] - gy_avg)
            dist[s] = 0.0
            heapq.heappush(pq, (h, 0.0, s))

        DIRS = [(1, 0), (-1, 0), (0, 1), (0, -1)]
        while pq:
            f, g, cur = heapq.heappop(pq)
            if cur in goals:
                path = [cur]
                while cur in parent:
                    cur = parent[cur]
                    path.append(cur)
                path.reverse()
                return path
            if g > dist.get(cur, 1e18):
                continue
            x, y, l = cur
            # 同层移动 (F.Cu 偏水平, B.Cu 偏垂直)
            for dx, dy in DIRS:
                nx, ny = x + dx, y + dy
                if 0 <= nx < GW and 0 <= ny < GH:
                    nidx = ny * GW + nx
                    if obs[l][nidx] == 0:
                        step = 1.0 if ((l == 0 and dy == 0) or (l == 1 and dx == 0)) else 1.25
                        if trace_owner[l][nidx] == cur_nid:
                            step = 0.2
                        ng = g + step
                        nxt = (nx, ny, l)
                        if ng < dist.get(nxt, 1e18):
                            dist[nxt] = ng
                            parent[nxt] = cur
                            h = abs(nx - gx_avg) + abs(ny - gy_avg)
                            heapq.heappush(pq, (ng + h * 1.15, ng, nxt))
            # 换层过孔 (检查 via_blk 避免撞异网焊盘/安装孔)
            nl = 1 - l
            idx = y * GW + x
            if obs[nl][idx] == 0 and via_blk[idx] == 0 and via_owner[idx] in (0, cur_nid):
                ng = g + 24.0
                nxt = (x, y, nl)
                if ng < dist.get(nxt, 1e18):
                    dist[nxt] = ng
                    parent[nxt] = cur
                    h = abs(x - gx_avg) + abs(y - gy_avg)
                    heapq.heappush(pq, (ng + h * 1.15, ng, nxt))
        return None

    unrouted = []
    for net in ordered_nets:
        pads = nets[net]
        if len(pads) < 2:
            continue
        nid = net_id[net]
        w = net_width[net]
        obs = build_obstacle(nid, w)
        via_blk = build_via_block(nid)

        # 用 Prim 最小生成树把网络的所有焊盘连成一棵树
        connected = [pads[0]]
        remaining = list(pads[1:])
        net_tree_cells: Set[Tuple[int, int, int]] = set()
        gx0, gy0 = to_grid(pads[0].x, pads[0].y)
        net_tree_cells.add((gx0, gy0, 0))
        net_tree_cells.add((gx0, gy0, 1))

        while remaining:
            best_i = 0
            best_d = 1e18
            for i, rp in enumerate(remaining):
                for cp in connected:
                    d = abs(rp.x - cp.x) + abs(rp.y - cp.y)
                    if d < best_d:
                        best_d = d
                        best_i = i
            target = remaining.pop(best_i)
            tx, ty = to_grid(target.x, target.y)
            goals = {(tx, ty, 0), (tx, ty, 1)}

            path = astar(obs, via_blk, net_tree_cells, goals, nid)
            if not path:
                if w > 0.22:
                    w_try = 0.22
                    obs2 = build_obstacle(nid, w_try)
                    path = astar(obs2, via_blk, net_tree_cells, goals, nid)
                    if path:
                        w_use = w_try
                    else:
                        unrouted.append((net, target.ref, target.num))
                        connected.append(target)
                        net_tree_cells.add((tx, ty, 0))
                        net_tree_cells.add((tx, ty, 1))
                        continue
                else:
                    unrouted.append((net, target.ref, target.num))
                    connected.append(target)
                    net_tree_cells.add((tx, ty, 0))
                    net_tree_cells.add((tx, ty, 1))
                    continue
            else:
                w_use = w

            # 压缩连续共线路径为线段 + 过孔
            seg_start = path[0]
            prev = path[0]
            prev_dir = None
            for cur in path[1:]:
                net_tree_cells.add(cur)
                if cur[2] != prev[2]:
                    # 先输出前一段
                    if (seg_start[0], seg_start[1]) != (prev[0], prev[1]):
                        x1, y1 = from_grid(seg_start[0], seg_start[1])
                        x2, y2 = from_grid(prev[0], prev[1])
                        segments.append(Segment(x1, y1, x2, y2, w_use, prev[2], net))
                    # 若不是焊盘位置，打过孔
                    is_pad = any((abs(prev[0] - pgx) <= 1 and abs(prev[1] - pgy) <= 1) for pgx, pgy, _ in pad_cells.get(nid, []))
                    if not is_pad:
                        vx, vy = from_grid(prev[0], prev[1])
                        vias.append(Via(vx, vy, 0.5, 0.80, net))
                        via_owner[prev[1] * GW + prev[0]] = nid
                    seg_start = cur
                    prev_dir = None
                else:
                    d = (cur[0] - prev[0], cur[1] - prev[1])
                    if prev_dir is not None and d != prev_dir:
                        x1, y1 = from_grid(seg_start[0], seg_start[1])
                        x2, y2 = from_grid(prev[0], prev[1])
                        segments.append(Segment(x1, y1, x2, y2, w_use, prev[2], net))
                        seg_start = prev
                    prev_dir = d
                # 标记走线占用与实际线宽
                trace_owner[cur[2]][cur[1] * GW + cur[0]] = nid
                w100 = int(round(w_use * 100))
                if w100 > trace_w100[cur[2]][cur[1] * GW + cur[0]]:
                    trace_w100[cur[2]][cur[1] * GW + cur[0]] = w100
                prev = cur
            if (seg_start[0], seg_start[1]) != (prev[0], prev[1]):
                x1, y1 = from_grid(seg_start[0], seg_start[1])
                x2, y2 = from_grid(prev[0], prev[1])
                segments.append(Segment(x1, y1, x2, y2, w_use, prev[2], net))
            # 把精确焊盘坐标与端点对齐补短线（消除 0.12mm 网格量化误差）
            for ep in [path[0], path[-1]]:
                ex, ey = from_grid(ep[0], ep[1])
                for p in pads:
                    if math.hypot(p.x - ex, p.y - ey) < 0.25 and math.hypot(p.x - ex, p.y - ey) > 0.005:
                        segments.append(Segment(ex, ey, p.x, p.y, w_use, ep[2], net))
                        break
            connected.append(target)

    return ordered_nets, segments, vias, unrouted

# ====================== 几何 DRC 检查 ======================
def seg_point_dist(px, py, x1, y1, x2, y2):
    dx, dy = x2 - x1, y2 - y1
    l2 = dx * dx + dy * dy
    if l2 < 1e-9:
        return math.hypot(px - x1, py - y1)
    t = max(0.0, min(1.0, ((px - x1) * dx + (py - y1) * dy) / l2))
    return math.hypot(px - (x1 + t * dx), py - (y1 + t * dy))

def run_drc(fps: List[Footprint], segments: List[Segment], vias: List[Via]):
    violations = []
    pads = [p for fp in fps for p in fp.pads]
    # 1. 检查走线与异网焊盘距离
    for s in segments:
        for p in pads:
            if p.net == s.net and p.net != "":
                continue
            d = seg_point_dist(p.x, p.y, s.x1, s.y1, s.x2, s.y2) - (s.width / 2.0 + p.size / 2.0)
            if d < 0.14:
                violations.append(f"Trace({s.net}) vs Pad({p.ref}.{p.num}/{p.net}) gap={d:.3f}mm")
    # 2. 检查过孔与异网焊盘距离
    for v in vias:
        for p in pads:
            if p.net == v.net and p.net != "":
                continue
            d = math.hypot(v.x - p.x, v.y - p.y) - (v.size / 2.0 + p.size / 2.0)
            if d < 0.14:
                violations.append(f"Via({v.net}) vs Pad({p.ref}.{p.num}/{p.net}) gap={d:.3f}mm")
    return violations

# ====================== 导出 KiCad 8 工程 ======================
def uid(): return str(uuid.uuid4())

def export_kicad(fps: List[Footprint], nets: List[str], segments: List[Segment], vias: List[Via]):
    kdir = os.path.join(OUT_DIR, "kicad")
    os.makedirs(kdir, exist_ok=True)

    # 1. .kicad_pro
    pro = '''{
  "board": {
    "design_settings": {
      "defaults": { "board_outline_line_width": 0.15, "copper_line_width": 0.25 },
      "rules": { "min_clearance": 0.15, "min_track_width": 0.15, "min_via_diameter": 0.5, "min_via_drill": 0.3 }
    }
  },
  "meta": { "filename": "MiniBot.kicad_pro", "version": 1 },
  "net_settings": { "classes": [ { "name": "Default", "clearance": 0.2, "track_width": 0.254, "via_diameter": 0.6, "via_drill": 0.3 } ] }
}
'''
    with open(os.path.join(kdir, "MiniBot.kicad_pro"), "w", encoding="utf-8") as f:
        f.write(pro)

    # 2. .kicad_pcb (KiCad 8 标准格式)
    net_idx = {"": 0}
    lines = [
        '(kicad_pcb',
        '  (version 20240108)',
        '  (generator "minibot_pcb_gen")',
        '  (general (thickness 1.6))',
        '  (paper "A4")',
        '  (layers',
        '    (0 "F.Cu" signal)',
        '    (31 "B.Cu" signal)',
        '    (36 "B.SilkS" user "B.Silkscreen")',
        '    (37 "F.SilkS" user "F.Silkscreen")',
        '    (38 "B.Mask" user)',
        '    (39 "F.Mask" user)',
        '    (44 "Edge.Cuts" user)',
        '    (49 "F.Fab" user)',
        '  )',
        '  (setup (pad_to_mask_clearance 0.05))',
        '  (net 0 "")',
    ]
    for i, n in enumerate(nets, 1):
        net_idx[n] = i
        lines.append(f'  (net {i} "{n}")')

    # 板框 Edge.Cuts (圆角矩形)
    r = CORNER_R
    edges = [
        (r, 0, BOARD_W - r, 0),
        (BOARD_W, r, BOARD_W, BOARD_H - r),
        (BOARD_W - r, BOARD_H, r, BOARD_H),
        (0, BOARD_H - r, 0, r),
    ]
    for x1, y1, x2, y2 in edges:
        lines.append(f'  (gr_line (start {x1:.3f} {y1:.3f}) (end {x2:.3f} {y2:.3f}) (stroke (width 0.15) (type solid)) (layer "Edge.Cuts") (uuid "{uid()}"))')
    arcs = [
        (BOARD_W - r, 0, BOARD_W - r + r * 0.7071, r - r * 0.7071, BOARD_W, r),
        (BOARD_W, BOARD_H - r, BOARD_W - r + r * 0.7071, BOARD_H - r + r * 0.7071, BOARD_W - r, BOARD_H),
        (r, BOARD_H, r - r * 0.7071, BOARD_H - r + r * 0.7071, 0, BOARD_H - r),
        (0, r, r - r * 0.7071, r - r * 0.7071, r, 0),
    ]
    for x1, y1, xm, ym, x2, y2 in arcs:
        lines.append(f'  (gr_arc (start {x1:.3f} {y1:.3f}) (mid {xm:.3f} {ym:.3f}) (end {x2:.3f} {y2:.3f}) (stroke (width 0.15) (type solid)) (layer "Edge.Cuts") (uuid "{uid()}"))')

    # 标题丝印
    lines.append(f'  (gr_text "MiniBot ESP32-S3 v1.0" (at 39.0 37.5 0) (layer "F.SilkS") (uuid "{uid()}") (effects (font (size 1.2 1.2) (thickness 0.2))))')
    lines.append(f'  (gr_text "ANTENNA KEEPOUT" (at 67.6 53.2 90) (layer "F.SilkS") (uuid "{uid()}") (effects (font (size 0.9 0.9) (thickness 0.15))))')

    # 封装与焊盘
    for fp in fps:
        lines.append(f'  (footprint "MiniBot:{fp.value}" (layer "F.Cu") (uuid "{uid()}") (at {fp.x:.3f} {fp.y:.3f})')
        lines.append(f'    (property "Reference" "{fp.ref}" (at 0 -1.5 0) (layer "F.SilkS") (uuid "{uid()}") (effects (font (size 1.0 1.0) (thickness 0.15))))')
        lines.append(f'    (property "Value" "{fp.value}" (at 0 1.5 0) (layer "F.Fab") (uuid "{uid()}") (effects (font (size 0.8 0.8) (thickness 0.12))))')
        if fp.rect:
            x1, y1, x2, y2 = fp.rect
            rx1, ry1, rx2, ry2 = x1 - fp.x, y1 - fp.y, x2 - fp.x, y2 - fp.y
            lines.append(f'    (fp_rect (start {rx1:.3f} {ry1:.3f}) (end {rx2:.3f} {ry2:.3f}) (stroke (width 0.15) (type solid)) (fill none) (layer "F.SilkS") (uuid "{uid()}"))')
        for p in fp.pads:
            px, py = p.x - fp.x, p.y - fp.y
            ptype = "np_thru_hole" if fp.ref.startswith("H") else "thru_hole"
            ni = net_idx.get(p.net, 0)
            net_s = f' (net {ni} "{p.net}")' if (ptype == "thru_hole" and ni > 0) else ""
            layers = '"*.Cu" "*.Mask"' if ptype == "thru_hole" else '"*.Cu" "*.Mask"'
            lines.append(f'    (pad "{p.num}" {ptype} {p.shape} (at {px:.3f} {py:.3f}) (size {p.size:.3f} {p.size:.3f}) (drill {p.drill:.3f}) (layers {layers}){net_s} (uuid "{uid()}"))')
        lines.append('  )')

    # 走线与过孔
    for s in segments:
        lname = "F.Cu" if s.layer == 0 else "B.Cu"
        lines.append(f'  (segment (start {s.x1:.3f} {s.y1:.3f}) (end {s.x2:.3f} {s.y2:.3f}) (width {s.width:.3f}) (layer "{lname}") (net {net_idx[s.net]}) (uuid "{uid()}"))')
    for v in vias:
        lines.append(f'  (via (at {v.x:.3f} {v.y:.3f}) (size {v.size:.3f}) (drill {v.drill:.3f}) (layers "F.Cu" "B.Cu") (net {net_idx[v.net]}) (uuid "{uid()}"))')

    # 天线净空区 keepout + 底层 GND 铺铜区
    ax0, ay0, ax1, ay1 = ANTENNA_KEEPOUT
    lines.append(f'''  (zone (net 0) (net_name "") (layers "F&B.Cu") (uuid "{uid()}")
    (keepout (tracks not_allowed) (vias not_allowed) (pads allowed) (copperpour not_allowed) (footprints allowed))
    (polygon (pts (xy {ax0:.2f} {ay0:.2f}) (xy {ax1:.2f} {ay0:.2f}) (xy {ax1:.2f} {ay1:.2f}) (xy {ax0:.2f} {ay1:.2f})))
  )''')
    gnd_id = net_idx.get("GND", 0)
    if gnd_id:
        lines.append(f'''  (zone (net {gnd_id}) (net_name "GND") (layer "B.Cu") (uuid "{uid()}")
    (connect_pads (clearance 0.25))
    (fill yes (thermal_gap 0.3) (thermal_bridge_width 0.35))
    (polygon (pts (xy 0.8 0.8) (xy {BOARD_W-0.8:.2f} 0.8) (xy {BOARD_W-0.8:.2f} {BOARD_H-0.8:.2f}) (xy 0.8 {BOARD_H-0.8:.2f})))
  )''')

    lines.append(')')
    with open(os.path.join(kdir, "MiniBot.kicad_pcb"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    # 3. .kicad_sch (简化可读原理图，带全部网络标签)
    sch = [
        '(kicad_sch',
        '  (version 20231120)',
        '  (generator "minibot_pcb_gen")',
        f'  (uuid "{uid()}")',
        '  (paper "A3")',
        '  (title_block (title "MiniBot ESP32-S3 N16R8 Mainboard") (rev "1.0") (company "MiniBot DIY"))',
    ]
    # 把每个模块的引脚连接关系以全局标签/文本表清晰呈现到原理图上
    cx, cy = 25.0, 25.0
    for fp in fps:
        if fp.ref.startswith("H"):
            continue
        sch.append(f'  (text "{fp.ref} ({fp.value}): {fp.desc}" (at {cx:.1f} {cy:.1f} 0) (effects (font (size 1.6 1.6)) (justify left)) (uuid "{uid()}"))')
        py = cy + 3.5
        for p in fp.pads:
            if not p.net:
                continue
            sch.append(f'  (text "  Pin {p.num} [{p.label or p.num}] -> {p.net}" (at {cx:.1f} {py:.1f} 0) (effects (font (size 1.2 1.2)) (justify left)) (uuid "{uid()}"))')
            py += 2.6
        cy = py + 5.0
        if cy > 250.0:
            cy = 25.0
            cx += 95.0
    sch.append(')')
    with open(os.path.join(kdir, "MiniBot.kicad_sch"), "w", encoding="utf-8") as f:
        f.write("\n".join(sch) + "\n")

# ====================== 导出嘉立创标准 Gerber RS-274X + Excellon ======================
def mm_to_g(v: float) -> int:
    # 4.6 format (mm * 1e6), Y 轴向上 (Gerber 标准坐标系: y_gerber = BOARD_H - y_kicad)
    return int(round(v * 1000000))

def export_gerber(fps: List[Footprint], segments: List[Segment], vias: List[Via]):
    gdir = os.path.join(OUT_DIR, "gerber")
    os.makedirs(gdir, exist_ok=True)
    pads = [p for fp in fps for p in fp.pads]

    def g_header(title: str, apertures: Dict[int, str]):
        out = [
            f"G04 {title}*",
            "%FSLAX46Y46*%",
            "%MOMM*%",
            "%LPD*%",
        ]
        for dcode, spec in sorted(apertures.items()):
            out.append(f"%ADD{dcode}{spec}*%")
        return out

    def write_copper(filename: str, layer_idx: int):
        ap_map: Dict[str, int] = {}
        ap_defs: Dict[int, str] = {}
        next_d = 10
        def get_ap(spec: str) -> int:
            nonlocal next_d
            if spec not in ap_map:
                ap_map[spec] = next_d
                ap_defs[next_d] = spec
                next_d += 1
            return ap_map[spec]

        cmds = []
        # 焊盘
        for p in pads:
            if p.ref.startswith("H"):
                continue
            spec = f"R,{p.size:.3f}X{p.size:.3f}" if p.shape == "rect" else f"C,{p.size:.3f}"
            d = get_ap(spec)
            cmds.append(f"D{d}*")
            cmds.append(f"X{mm_to_g(p.x)}Y{mm_to_g(BOARD_H - p.y)}D03*")
        # 过孔
        for v in vias:
            d = get_ap(f"C,{v.size:.3f}")
            cmds.append(f"D{d}*")
            cmds.append(f"X{mm_to_g(v.x)}Y{mm_to_g(BOARD_H - v.y)}D03*")
        # 走线
        for s in segments:
            if s.layer != layer_idx:
                continue
            d = get_ap(f"C,{s.width:.3f}")
            cmds.append(f"D{d}*")
            cmds.append(f"X{mm_to_g(s.x1)}Y{mm_to_g(BOARD_H - s.y1)}D02*")
            cmds.append(f"X{mm_to_g(s.x2)}Y{mm_to_g(BOARD_H - s.y2)}D01*")

        out = g_header(filename, ap_defs) + cmds + ["M02*"]
        with open(os.path.join(gdir, filename), "w", encoding="ascii") as f:
            f.write("\n".join(out) + "\n")

    def write_mask(filename: str):
        ap_map, ap_defs, next_d = {}, {}, 10
        def get_ap(spec: str) -> int:
            nonlocal next_d
            if spec not in ap_map:
                ap_map[spec] = next_d; ap_defs[next_d] = spec; next_d += 1
            return ap_map[spec]
        cmds = []
        for p in pads:
            if p.ref.startswith("H"):
                continue
            sz = p.size + 0.12  # 阻焊开窗单边大 0.06mm
            spec = f"R,{sz:.3f}X{sz:.3f}" if p.shape == "rect" else f"C,{sz:.3f}"
            cmds.append(f"D{get_ap(spec)}*")
            cmds.append(f"X{mm_to_g(p.x)}Y{mm_to_g(BOARD_H - p.y)}D03*")
        out = g_header(filename, ap_defs) + cmds + ["M02*"]
        with open(os.path.join(gdir, filename), "w", encoding="ascii") as f:
            f.write("\n".join(out) + "\n")

    def write_silk(filename: str, top: bool):
        ap_defs = {10: "C,0.150"}
        cmds = ["D10*"]
        if top:
            for fp in fps:
                if fp.rect:
                    x1, y1, x2, y2 = fp.rect
                    pts = [(x1, y1), (x2, y1), (x2, y2), (x1, y2), (x1, y1)]
                    cmds.append(f"X{mm_to_g(pts[0][0])}Y{mm_to_g(BOARD_H - pts[0][1])}D02*")
                    for px, py in pts[1:]:
                        cmds.append(f"X{mm_to_g(px)}Y{mm_to_g(BOARD_H - py)}D01*")
        out = g_header(filename, ap_defs) + cmds + ["M02*"]
        with open(os.path.join(gdir, filename), "w", encoding="ascii") as f:
            f.write("\n".join(out) + "\n")

    def write_outline(filename: str):
        ap_defs = {10: "C,0.150"}
        cmds = ["D10*"]
        # 近似圆角矩形为 40 段折线（兼容所有 Gerber 解析器）
        pts = []
        corners = [
            (BOARD_W - CORNER_R, CORNER_R, -math.pi / 2, 0),
            (BOARD_W - CORNER_R, BOARD_H - CORNER_R, 0, math.pi / 2),
            (CORNER_R, BOARD_H - CORNER_R, math.pi / 2, math.pi),
            (CORNER_R, CORNER_R, math.pi, 3 * math.pi / 2),
        ]
        for cx, cy, a0, a1 in corners:
            for k in range(7):
                a = a0 + (a1 - a0) * k / 6.0
                pts.append((cx + CORNER_R * math.cos(a), cy + CORNER_R * math.sin(a)))
        pts.append(pts[0])
        cmds.append(f"X{mm_to_g(pts[0][0])}Y{mm_to_g(BOARD_H - pts[0][1])}D02*")
        for px, py in pts[1:]:
            cmds.append(f"X{mm_to_g(px)}Y{mm_to_g(BOARD_H - py)}D01*")
        out = g_header(filename, ap_defs) + cmds + ["M02*"]
        with open(os.path.join(gdir, filename), "w", encoding="ascii") as f:
            f.write("\n".join(out) + "\n")

    def write_drill(filename: str):
        tools: Dict[float, List[Tuple[float, float]]] = {}
        for p in pads:
            tools.setdefault(round(p.drill, 2), []).append((p.x, BOARD_H - p.y))
        for v in vias:
            tools.setdefault(round(v.drill, 2), []).append((v.x, BOARD_H - v.y))
        out = ["M48", "METRIC,TZ"]
        tmap = {}
        for idx, d in enumerate(sorted(tools.keys()), 1):
            tmap[d] = f"T{idx:02d}"
            out.append(f"{tmap[d]}C{d:.3f}")
        out.append("%")
        for d in sorted(tools.keys()):
            out.append(tmap[d])
            for x, y in tools[d]:
                out.append(f"X{x:.3f}Y{y:.3f}")
        out.append("M30")
        with open(os.path.join(gdir, filename), "w", encoding="ascii") as f:
            f.write("\n".join(out) + "\n")

    files = [
        "MiniBot.GTL", "MiniBot.GBL", "MiniBot.GTS", "MiniBot.GBS",
        "MiniBot.GTO", "MiniBot.GBO", "MiniBot.GKO", "MiniBot.DRL"
    ]
    write_copper("MiniBot.GTL", 0)
    write_copper("MiniBot.GBL", 1)
    write_mask("MiniBot.GTS")
    write_mask("MiniBot.GBS")
    write_silk("MiniBot.GTO", True)
    write_silk("MiniBot.GBO", False)
    write_outline("MiniBot.GKO")
    write_drill("MiniBot.DRL")

    zpath = os.path.join(gdir, "MiniBot_JLCPCB_Gerber.zip")
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as zf:
        for fn in files:
            zf.write(os.path.join(gdir, fn), fn)

# ====================== 导出高清 SVG 预览图 ======================
def export_svg(fps: List[Footprint], segments: List[Segment], vias: List[Via]):
    pdir = os.path.join(OUT_DIR, "preview")
    os.makedirs(pdir, exist_ok=True)
    S = 12.0  # 1mm = 12px
    W, H = int((BOARD_W + 10) * S), int((BOARD_H + 10) * S)
    OX, OY = 5 * S, 5 * S

    def render(filename: str, show_top: bool, show_bot: bool, title: str):
        svg = [
            f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">',
            f'<rect width="100%" height="100%" fill="#121418"/>',
            f'<text x="{OX}" y="{OY-14}" fill="#e6edf3" font-size="16" font-family="sans-serif">{title} ({BOARD_W}mm x {BOARD_H}mm)</text>',
            f'<rect x="{OX}" y="{OY}" width="{BOARD_W*S}" height="{BOARD_H*S}" rx="{CORNER_R*S}" fill="#0d4f2b" stroke="#ffd700" stroke-width="2"/>',
        ]
        # 天线净空区
        ax0, ay0, ax1, ay1 = ANTENNA_KEEPOUT
        svg.append(f'<rect x="{OX+ax0*S}" y="{OY+ay0*S}" width="{(ax1-ax0)*S}" height="{(ay1-ay0)*S}" fill="rgba(255,80,80,0.18)" stroke="#ff6666" stroke-dasharray="6,4"/>')
        svg.append(f'<text x="{OX+(ax0+ax1)/2*S}" y="{OY+(ay0+ay1)/2*S}" fill="#ff9999" font-size="11" text-anchor="middle" font-family="sans-serif">ANTENNA KEEPOUT</text>')

        # 走线
        for s in segments:
            if s.layer == 1 and show_bot:
                svg.append(f'<line x1="{OX+s.x1*S:.1f}" y1="{OY+s.y1*S:.1f}" x2="{OX+s.x2*S:.1f}" y2="{OY+s.y2*S:.1f}" stroke="#3b82f6" stroke-width="{s.width*S:.1f}" stroke-linecap="round" opacity="0.85"/>')
        for s in segments:
            if s.layer == 0 and show_top:
                svg.append(f'<line x1="{OX+s.x1*S:.1f}" y1="{OY+s.y1*S:.1f}" x2="{OX+s.x2*S:.1f}" y2="{OY+s.y2*S:.1f}" stroke="#ef4444" stroke-width="{s.width*S:.1f}" stroke-linecap="round" opacity="0.85"/>')

        # 过孔
        for v in vias:
            svg.append(f'<circle cx="{OX+v.x*S:.1f}" cy="{OY+v.y*S:.1f}" r="{v.size/2*S:.1f}" fill="#d4af37"/>')
            svg.append(f'<circle cx="{OX+v.x*S:.1f}" cy="{OY+v.y*S:.1f}" r="{v.drill/2*S:.1f}" fill="#121418"/>')

        # 焊盘 (XML 转义标签)
        def esc(t: str) -> str:
            return t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
        for fp in fps:
            if fp.rect:
                x1, y1, x2, y2 = fp.rect
                svg.append(f'<rect x="{OX+x1*S:.1f}" y="{OY+y1*S:.1f}" width="{(x2-x1)*S:.1f}" height="{(y2-y1)*S:.1f}" fill="none" stroke="#ffffff" stroke-width="1.5" opacity="0.85"/>')
            if fp.text_pos:
                tx, ty = fp.text_pos
                svg.append(f'<text x="{OX+tx*S:.1f}" y="{OY+ty*S:.1f}" fill="#ffffff" font-size="12" font-weight="bold" text-anchor="middle" font-family="sans-serif">{esc(fp.ref)} {esc(fp.value)}</text>')
            for p in fp.pads:
                px, py = OX + p.x * S, OY + p.y * S
                if fp.ref.startswith("H"):
                    svg.append(f'<circle cx="{px:.1f}" cy="{py:.1f}" r="{p.size/2*S:.1f}" fill="none" stroke="#ffd700" stroke-width="1.5"/>')
                    svg.append(f'<circle cx="{px:.1f}" cy="{py:.1f}" r="{p.drill/2*S:.1f}" fill="#121418"/>')
                else:
                    col = "#f59e0b" if p.net in ("5V", "BAT+", "BAT_SW") else ("#22d3ee" if p.net == "3V3" else "#e2e8f0")
                    if p.shape == "rect":
                        r = p.size / 2 * S
                        svg.append(f'<rect x="{px-r:.1f}" y="{py-r:.1f}" width="{2*r:.1f}" height="{2*r:.1f}" fill="{col}"/>')
                    else:
                        svg.append(f'<circle cx="{px:.1f}" cy="{py:.1f}" r="{p.size/2*S:.1f}" fill="{col}"/>')
                    svg.append(f'<circle cx="{px:.1f}" cy="{py:.1f}" r="{p.drill/2*S:.1f}" fill="#121418"/>')
                    if p.label and show_top:
                        svg.append(f'<text x="{px:.1f}" y="{py-p.size/2*S-2:.1f}" fill="#fef08a" font-size="7" text-anchor="middle" font-family="monospace">{esc(p.label)}</text>')
        svg.append('</svg>')
        with open(os.path.join(pdir, filename), "w", encoding="utf-8") as f:
            f.write("\n".join(svg))

    render("top_assembly.svg", True, True, "MiniBot Mainboard - Top + Bottom Copper &amp; Assembly")
    render("bottom_copper.svg", False, True, "MiniBot Mainboard - Bottom Copper (B.Cu)")

if __name__ == "__main__":
    fps = build_components()
    boost = []
    best = None
    for attempt in range(8):
        nets, segs, vias, unrouted = route_board(fps, boost, seed=attempt)
        if best is None or len(unrouted) < len(best[3]):
            best = (nets, segs, vias, unrouted)
        if not unrouted:
            break
        for u in unrouted:
            if u[0] not in boost and u[0] != "GND":
                boost.append(u[0])
    nets, segs, vias, unrouted = best
    drc = run_drc(fps, segs, vias)
    export_kicad(fps, nets, segs, vias)
    export_gerber(fps, segs, vias)
    export_svg(fps, segs, vias)
    print(f"Nets: {len(nets)}, Segments: {len(segs)}, Vias: {len(vias)}")
    print(f"Unrouted: {len(unrouted)} -> {unrouted}")
    print(f"DRC violations: {len(drc)}")
    for v in drc[:10]:
        print("  DRC:", v)

