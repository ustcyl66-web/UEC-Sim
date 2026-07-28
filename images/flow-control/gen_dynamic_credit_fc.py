#!/usr/bin/env python3
"""Generate Dynamic Perception Credit Flow-Control diagram."""

from PIL import Image, ImageDraw, ImageFont
import math
import os

W, H = 1600, 1100
BG = (248, 249, 252)
TITLE_BG = (36, 48, 72)

# Palette aligned with existing SUET-style diagrams
ORANGE = (232, 140, 48)
ORANGE_DK = (196, 108, 28)
GREEN = (92, 168, 92)
GREEN_DK = (58, 128, 58)
PURPLE = (168, 152, 196)
PURPLE_DK = (120, 100, 160)
BLUE = (72, 128, 196)
BLUE_DK = (48, 96, 160)
HOT_RED = (210, 72, 64)
COLD_CYAN = (64, 148, 168)
GRAY = (90, 98, 112)
LIGHT = (255, 255, 255)
LINE = (70, 78, 92)
MUTED = (120, 128, 140)

FONT = "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc"
FALLBACK = "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf"


def font(size):
    path = FONT if os.path.exists(FONT) else FALLBACK
    return ImageFont.truetype(path, size)


def round_rect(draw, xy, r, fill, outline=None, width=2):
    draw.rounded_rectangle(xy, radius=r, fill=fill, outline=outline, width=width)


def center_text(draw, cx, cy, text, f, fill=(30, 34, 42), anchor="mm"):
    draw.text((cx, cy), text, font=f, fill=fill, anchor=anchor)


def arrow(draw, x1, y1, x2, y2, fill=LINE, width=3, head=12):
    draw.line([(x1, y1), (x2, y2)], fill=fill, width=width)
    ang = math.atan2(y2 - y1, x2 - x1)
    p1 = (x2 - head * math.cos(ang - 0.45), y2 - head * math.sin(ang - 0.45))
    p2 = (x2 - head * math.cos(ang + 0.45), y2 - head * math.sin(ang + 0.45))
    draw.polygon([(x2, y2), p1, p2], fill=fill)


def dashed_line(draw, x1, y1, x2, y2, fill=MUTED, width=2, dash=10, gap=6):
    dx, dy = x2 - x1, y2 - y1
    length = math.hypot(dx, dy) or 1
    ux, uy = dx / length, dy / length
    t = 0
    while t < length:
        t2 = min(t + dash, length)
        draw.line(
            [(x1 + ux * t, y1 + uy * t), (x1 + ux * t2, y1 + uy * t2)],
            fill=fill,
            width=width,
        )
        t += dash + gap


def draw_credit_bar(draw, x, y, w, h, fill_ratio, color, label, sub):
    round_rect(draw, (x, y, x + w, y + h), 8, (235, 238, 244), GRAY, 2)
    fill_w = max(8, int((w - 8) * fill_ratio))
    round_rect(draw, (x + 4, y + 4, x + 4 + fill_w, y + h - 4), 5, color, None)
    center_text(draw, x + w / 2, y + h / 2 - 8, label, font(18), LIGHT if fill_ratio > 0.35 else (40, 44, 52))
    center_text(draw, x + w / 2, y + h / 2 + 14, sub, font(14), LIGHT if fill_ratio > 0.35 else MUTED)


def main():
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)

    # Title banner
    d.rectangle([0, 0, W, 78], fill=TITLE_BG)
    center_text(d, W / 2, 28, "动态感知流控（Perception-Responsive Credit）", font(30), LIGHT)
    center_text(
        d,
        W / 2,
        58,
        "发方驱动 · 下游按需感知 · 热端口扩容至 1 BDP · 冷端口及时回收",
        font(18),
        (190, 200, 220),
    )

    # ===== Left: Sender =====
    sx0, sy0, sx1, sy1 = 40, 120, 320, 700
    round_rect(d, (sx0, sy0, sx1, sy1), 16, (255, 245, 232), ORANGE, 3)
    d.rectangle([sx0, sy0, sx1, sy0 + 48], fill=ORANGE)
    # fix top corners visually
    round_rect(d, (sx0, sy0, sx1, sy0 + 48), 12, ORANGE, ORANGE, 1)
    d.rectangle([sx0, sy0 + 24, sx1, sy0 + 48], fill=ORANGE)
    center_text(d, (sx0 + sx1) / 2, sy0 + 24, "上游 · 发端 (Sender)", font(22), LIGHT)

    center_text(d, (sx0 + sx1) / 2, 195, "发方驱动机制", font(20), ORANGE_DK)
    center_text(d, (sx0 + sx1) / 2, 225, "Sender-driven", font(15), MUTED)

    # Demand blocks
    for i, (title, sub, y) in enumerate(
        [
            ("Tx Demand", "传输需求上报", 270),
            ("Eager / Credit Req", "主动申请 Credit", 360),
            ("Traffic Monitor", "端口活跃度感知", 450),
        ]
    ):
        round_rect(d, (sx0 + 28, y, sx1 - 28, y + 70), 10, LIGHT, ORANGE, 2)
        center_text(d, (sx0 + sx1) / 2, y + 26, title, font(17), ORANGE_DK)
        center_text(d, (sx0 + sx1) / 2, y + 50, sub, font(14), GRAY)

    round_rect(d, (sx0 + 28, 560, sx1 - 28, 660), 10, (255, 236, 210), ORANGE_DK, 2)
    center_text(d, (sx0 + sx1) / 2, 595, "按需声明带宽意图", font(16), ORANGE_DK)
    center_text(d, (sx0 + sx1) / 2, 625, "驱动下游动态响应", font(16), ORANGE_DK)

    # ===== Center: Perception-Response Controller =====
    cx0, cy0, cx1, cy1 = 380, 120, 1220, 700
    round_rect(d, (cx0, cy0, cx1, cy1), 16, (244, 240, 252), PURPLE_DK, 3)
    round_rect(d, (cx0, cy0, cx1, cy0 + 48), 12, PURPLE_DK, PURPLE_DK, 1)
    d.rectangle([cx0, cy0 + 24, cx1, cy0 + 48], fill=PURPLE_DK)
    center_text(d, (cx0 + cx1) / 2, cy0 + 24, "感知-响应式 Credit 动态调整策略", font(22), LIGHT)

    # Perception module
    round_rect(d, (410, 190, 680, 360), 12, LIGHT, PURPLE, 2)
    center_text(d, 545, 215, "① 下游感知 (Sense)", font(18), PURPLE_DK)
    center_text(d, 545, 245, "感知上游传输需求", font(15), GRAY)
    items = ["端口热度检测", "队列/缓存占用", "需求到达率"]
    for i, t in enumerate(items):
        y = 275 + i * 28
        d.ellipse([435, y - 6, 447, y + 6], fill=PURPLE)
        d.text((460, y), t, font=font(15), fill=GRAY, anchor="lm")

    # Decision module
    round_rect(d, (710, 190, 980, 360), 12, LIGHT, BLUE, 2)
    center_text(d, 845, 215, "② 策略决策 (Decide)", font(18), BLUE_DK)
    center_text(d, 845, 245, "热/冷端口分类", font(15), GRAY)
    for i, (t, c) in enumerate(
        [("热端口 → 扩容", HOT_RED), ("冷端口 → 回收", COLD_CYAN), ("目标：1 BDP / 最小占用", BLUE_DK)]
    ):
        y = 275 + i * 28
        d.ellipse([735, y - 6, 747, y + 6], fill=c)
        d.text((760, y), t, font=font(15), fill=GRAY, anchor="lm")

    # Actuate module
    round_rect(d, (1010, 190, 1190, 360), 12, LIGHT, GREEN, 2)
    center_text(d, 1100, 215, "③ 响应 (Act)", font(18), GREEN_DK)
    center_text(d, 1100, 255, "Credit 下发", font(15), GRAY)
    center_text(d, 1100, 285, "/ 回收执行", font(15), GRAY)
    center_text(d, 1100, 325, "闭环反馈", font(15), GREEN_DK)

    # Arrows between sense-decide-act
    arrow(d, 680, 275, 705, 275, PURPLE_DK, 3)
    arrow(d, 980, 275, 1005, 275, BLUE_DK, 3)

    # Hot / Cold port panels
    # Hot
    round_rect(d, (410, 390, 780, 660), 12, (255, 242, 240), HOT_RED, 3)
    center_text(d, 595, 415, "热端口 (Hot Port)", font(20), HOT_RED)
    center_text(d, 595, 445, "高需求 · 持续活跃", font(14), MUTED)
    draw_credit_bar(d, 440, 475, 300, 56, 1.0, HOT_RED, "Credit = 1 BDP", "扩容至带宽时延积")
    center_text(d, 595, 560, "线速无损转发", font(18), HOT_RED)
    center_text(d, 595, 590, "Wire-speed · Lossless", font(14), MUTED)
    center_text(d, 595, 625, "保障吞吐，避免反压丢包", font(14), GRAY)

    # Cold
    round_rect(d, (820, 390, 1190, 660), 12, (236, 248, 250), COLD_CYAN, 3)
    center_text(d, 1005, 415, "冷端口 (Cold Port)", font(20), COLD_CYAN)
    center_text(d, 1005, 445, "低需求 · 空闲/稀疏", font(14), MUTED)
    draw_credit_bar(d, 850, 475, 300, 56, 0.22, COLD_CYAN, "Credit 收缩", "及时回收配额")
    center_text(d, 1005, 560, "规避缓存无效占用", font(18), COLD_CYAN)
    center_text(d, 1005, 590, "Reclaim · Avoid waste", font(14), MUTED)
    center_text(d, 1005, 625, "释放资源给热端口复用", font(14), GRAY)

    # ===== Right: Downstream =====
    rx0, ry0, rx1, ry1 = 1280, 120, 1560, 700
    round_rect(d, (rx0, ry0, rx1, ry1), 16, (236, 248, 238), GREEN, 3)
    round_rect(d, (rx0, ry0, rx1, ry0 + 48), 12, GREEN, GREEN, 1)
    d.rectangle([rx0, ry0 + 24, rx1, ry0 + 48], fill=GREEN)
    center_text(d, (rx0 + rx1) / 2, ry0 + 24, "下游 · 收端/交换", font(22), LIGHT)

    center_text(d, (rx0 + rx1) / 2, 195, "按需感知上游", font(18), GREEN_DK)
    center_text(d, (rx0 + rx1) / 2, 225, "On-demand Sensing", font(14), MUTED)

    for title, sub, y in [
        ("Credit Pool", "共享 Credit 资源池", 270),
        ("Port State", "热/冷状态机", 360),
        ("Buffer Mgr", "缓存配额管理", 450),
    ]:
        round_rect(d, (rx0 + 28, y, rx1 - 28, y + 70), 10, LIGHT, GREEN, 2)
        center_text(d, (rx0 + rx1) / 2, y + 26, title, font(17), GREEN_DK)
        center_text(d, (rx0 + rx1) / 2, y + 50, sub, font(14), GRAY)

    round_rect(d, (rx0 + 28, 560, rx1 - 28, 660), 10, (220, 242, 222), GREEN_DK, 2)
    center_text(d, (rx0 + rx1) / 2, 595, "响应 Credit 调整", font(16), GREEN_DK)
    center_text(d, (rx0 + rx1) / 2, 625, "反馈发端授权", font(16), GREEN_DK)

    # Cross-layer flow arrows (demand / credit)
    # Demand: sender -> controller
    arrow(d, sx1 + 4, 305, cx0 - 4, 305, ORANGE, 4)
    d.text((sx1 + 10, 280), "Demand", font=font(13), fill=ORANGE)

    # Credit grant: controller -> sender (feedback)
    arrow(d, cx0 - 4, 520, sx1 + 4, 520, HOT_RED, 4)
    d.text((sx1 + 10, 528), "Credit Grant", font=font(13), fill=HOT_RED)

    # Sense link to downstream
    arrow(d, cx1 + 4, 275, rx0 - 4, 275, PURPLE_DK, 4)
    d.text((cx1 + 8, 250), "Sense", font=font(13), fill=PURPLE_DK)

    # Actuate credit to downstream
    arrow(d, cx1 + 4, 520, rx0 - 4, 520, GREEN_DK, 4)
    d.text((cx1 + 8, 528), "Adjust", font=font(13), fill=GREEN_DK)

    # Bottom balance panel
    round_rect(d, (40, 740, 1560, 1040), 16, LIGHT, BLUE_DK, 3)
    round_rect(d, (40, 740, 1560, 788), 12, BLUE_DK, BLUE_DK, 1)
    d.rectangle([40, 764, 1560, 788], fill=BLUE_DK)
    center_text(d, W / 2, 764, "目标：性能与资源利用率的最佳平衡", font(22), LIGHT)

    # Three outcome cards
    cards = [
        (70, ORANGE, "发方驱动闭环", "上游主动申报需求\n下游即时感知响应\nCredit 随需求动态变化"),
        (560, HOT_RED, "热端口保障性能", "Credit 扩容至 1 BDP\n支撑线速无损转发\n消除瓶颈与反压损耗"),
        (1050, COLD_CYAN, "冷端口提升利用率", "及时回收空闲配额\n规避缓存无效占用\n资源向热流量倾斜"),
    ]
    for x, color, title, body in cards:
        round_rect(d, (x, 820, x + 440, 1005), 12, (248, 250, 255), color, 2)
        center_text(d, x + 220, 850, title, font(18), color)
        for i, line in enumerate(body.split("\n")):
            center_text(d, x + 220, 890 + i * 32, line, font(16), GRAY)

    # Subtle process flow under title area
    d.text((60, 1055), "机制链路：感知上游需求 → 热/冷判定 → Credit 扩容/回收 → 线速无损 & 资源复用", font=font(15), fill=MUTED)

    out_repo = "/workspace/images/flow-control/DynamicPerceptionCreditFC.png"
    out_art = "/opt/cursor/artifacts/DynamicPerceptionCreditFC.png"
    os.makedirs(os.path.dirname(out_repo), exist_ok=True)
    os.makedirs("/opt/cursor/artifacts", exist_ok=True)
    img.save(out_repo, "PNG", optimize=True)
    img.save(out_art, "PNG", optimize=True)
    print(f"saved {out_repo}")
    print(f"saved {out_art}")


if __name__ == "__main__":
    main()
