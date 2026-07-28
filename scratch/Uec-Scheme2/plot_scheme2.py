#!/usr/bin/env python3
"""Plot UEC Scheme2 (CBFC+LLR speculative) verification results."""

from __future__ import annotations

import argparse
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


# Physical print size: 3.41 cm × 3.73 cm
FIG_W_IN = 3.41 / 2.54
FIG_H_IN = 3.73 / 2.54
FIG_DPI = 300


def load_csv(path: Path):
    times, ratios, nacks, retran, occ = [], [], [], [], []
    with path.open() as f:
        header = f.readline()
        for line in f:
            parts = line.strip().split(",")
            if len(parts) < 9:
                continue
            times.append(float(parts[0]) * 1e6)  # µs
            ratios.append(float(parts[2]))
            occ.append(float(parts[3]))
            nacks.append(float(parts[7]))
            retran.append(float(parts[8]))
    return times, ratios, nacks, retran, occ


def load_summary(path: Path) -> dict:
    out = {}
    if not path.exists():
        return out
    for line in path.read_text().splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            out[k.strip()] = float(v.strip())
    return out


def apply_compact_fonts() -> None:
    """Fonts sized for a 3.41×3.73 cm figure."""
    plt.rcParams.update(
        {
            "font.size": 7,
            "axes.titlesize": 8,
            "axes.labelsize": 7,
            "xtick.labelsize": 6,
            "ytick.labelsize": 6,
            "legend.fontsize": 6,
            "figure.titlesize": 8,
        }
    )


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--indir", default="results/scheme2")
    ap.add_argument("--outdir", default="results/scheme2")
    ap.add_argument("--artifact-dir", default="/opt/cursor/artifacts")
    args = ap.parse_args()

    apply_compact_fonts()

    indir = Path(args.indir)
    outdir = Path(args.outdir)
    artifact = Path(args.artifact_dir)
    outdir.mkdir(parents=True, exist_ok=True)
    artifact.mkdir(parents=True, exist_ok=True)

    normal = indir / "scheme2_normal.csv"
    congested = indir / "scheme2_congested.csv"
    summary = load_summary(indir / "summary.txt")

    tn, rn, nn, xn, on = load_csv(normal)
    tc, rc, nc, xc, oc = load_csv(congested)

    nr = summary.get("normal_ratio", rn[-1] if rn else 0)
    cr = summary.get("congested_ratio", rc[-1] if rc else 0)
    drop = summary.get("relative_drop_pct", (1 - cr / max(nr, 1e-9)) * 100)

    # Figure 1: line-rate ratio over time (non-congested ≈1.0, congested ≈0.8)
    fig, ax = plt.subplots(figsize=(FIG_W_IN, FIG_H_IN))
    ax.plot(tn, rn, color="#0B6E4F", lw=1.2, label="Normal (drain=C)")
    ax.plot(tc, rc, color="#C44536", lw=1.2, label="Congested (drain=0.8C)")
    ax.axhline(1.0, color="#0B6E4F", ls="--", lw=0.7, alpha=0.7)
    ax.axhline(0.8, color="#C44536", ls="--", lw=0.7, alpha=0.7)
    ax.set_xlabel("Time (µs)")
    ax.set_ylabel("Goodput / line-rate")
    ax.set_ylim(0.0, 1.15)
    ax.set_title("Scheme2: line-rate vs congestion")
    ax.legend(loc="lower right", frameon=False, borderpad=0.2, handlelength=1.2)
    ax.grid(True, alpha=0.3)
    ax.text(
        0.03,
        0.97,
        f"Normal ≈ {nr:.3f}×C\nCongested ≈ {cr:.3f}×C (↓{drop:.0f}%)",
        transform=ax.transAxes,
        fontsize=5.5,
        va="top",
        bbox=dict(boxstyle="round,pad=0.25", fc="white", ec="#cccccc", alpha=0.9),
    )
    fig.tight_layout(pad=0.15)
    out1 = outdir / "scheme2_line_rate_vs_congestion.png"
    fig.savefig(out1, dpi=FIG_DPI)
    fig.savefig(artifact / "scheme2_line_rate_vs_congestion.png", dpi=FIG_DPI)
    plt.close(fig)

    # Figure 2: bar comparison of final ratios
    fig, ax = plt.subplots(figsize=(FIG_W_IN, FIG_H_IN))
    labels = ["Normal\n(drain=C)", "Congested\n(drain=0.8C)"]
    vals = [nr, cr]
    colors = ["#0B6E4F", "#C44536"]
    bars = ax.bar(labels, vals, color=colors, width=0.55)
    ax.axhline(1.0, color="#888888", ls="--", lw=0.7)
    ax.axhline(0.8, color="#888888", ls=":", lw=0.7)
    ax.set_ylim(0, 1.15)
    ax.set_ylabel("Goodput / line-rate")
    ax.set_title(f"Scheme2: congested ↓{drop:.0f}%")
    for b, v in zip(bars, vals):
        ax.text(
            b.get_x() + b.get_width() / 2,
            v + 0.03,
            f"{v:.3f}",
            ha="center",
            fontsize=7,
            fontweight="bold",
        )
    ax.grid(True, axis="y", alpha=0.3)
    fig.tight_layout(pad=0.15)
    out2 = outdir / "scheme2_throughput_bars.png"
    fig.savefig(out2, dpi=FIG_DPI)
    fig.savefig(artifact / "scheme2_throughput_bars.png", dpi=FIG_DPI)
    plt.close(fig)

    print(f"Wrote {out1} ({FIG_W_IN*2.54:.2f}×{FIG_H_IN*2.54:.2f} cm @ {FIG_DPI} DPI)")
    print(f"Wrote {out2} ({FIG_W_IN*2.54:.2f}×{FIG_H_IN*2.54:.2f} cm @ {FIG_DPI} DPI)")
    print(f"Artifacts also copied to {artifact}")


if __name__ == "__main__":
    main()
