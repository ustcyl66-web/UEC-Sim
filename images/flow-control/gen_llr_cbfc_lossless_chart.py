#!/usr/bin/env python3
"""Line chart: per-port LLR+CBFC buffer vs lossless distance."""

import os
import matplotlib.pyplot as plt
import matplotlib
from matplotlib import font_manager

matplotlib.rcParams["axes.unicode_minus"] = False

FONT = "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc"
if not os.path.exists(FONT):
    FONT = "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf"
font_manager.fontManager.addfont(FONT)
prop = font_manager.FontProperties(fname=FONT)
plt.rcParams["font.family"] = prop.get_name()

fig, ax = plt.subplots(figsize=(8, 5.5), dpi=160)
fig.patch.set_facecolor("white")
ax.set_facecolor("white")

# Both lines: (0, 0) -> (1 MB, 1000 m)
x = [0, 1]
y_th7 = [0, 1000]
y_llr = [0, 1000]

ax.plot(
    x,
    y_th7,
    color="#D32F2F",
    linewidth=2.4,
    label="博通TH7",
    zorder=3,
)
ax.plot(
    x,
    y_llr,
    color="#1565C0",
    linewidth=2.4,
    linestyle="--",
    label="LLR与CBFC协同",
    zorder=4,
)

ax.set_xlim(0, 1)
ax.set_ylim(0, 2000)
ax.set_xticks([0, 0.5, 1.0])
ax.set_xticklabels(["0", "0.5", "1.0"])
ax.set_yticks([0, 500, 1000, 1500, 2000])

ax.set_xlabel("每端口LLR+CBFC缓存 (MB)", fontproperties=prop, fontsize=12)
ax.set_ylabel("无损距离 (m)", fontproperties=prop, fontsize=12)

ax.grid(True, linestyle=":", linewidth=0.8, color="#B0B8C4", zorder=0)
ax.spines["top"].set_visible(False)
ax.spines["right"].set_visible(False)
ax.spines["left"].set_color("#555555")
ax.spines["bottom"].set_color("#555555")
ax.tick_params(colors="#333333", labelsize=10)

legend = ax.legend(
    loc="upper left",
    frameon=True,
    fancybox=False,
    edgecolor="#CCCCCC",
    fontsize=11,
    prop=prop,
)
for text in legend.get_texts():
    text.set_fontproperties(prop)

fig.tight_layout()

out_repo = "/workspace/images/flow-control/LLR_CBFC_LosslessDistance.png"
out_art = "/opt/cursor/artifacts/LLR_CBFC_LosslessDistance.png"
os.makedirs(os.path.dirname(out_repo), exist_ok=True)
os.makedirs("/opt/cursor/artifacts", exist_ok=True)
fig.savefig(out_repo, dpi=160, bbox_inches="tight", facecolor="white")
fig.savefig(out_art, dpi=160, bbox_inches="tight", facecolor="white")
print(f"saved {out_repo}")
print(f"saved {out_art}")
