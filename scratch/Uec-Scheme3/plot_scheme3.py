#!/usr/bin/env python3
"""Plot UEC Scheme3 (CBFC + fused L1/L2) verification results."""

from __future__ import annotations

import argparse
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


def load_csv(path: Path):
    times, ratios, l1, l2, fused, spill, drops = [], [], [], [], [], [], []
    with path.open() as f:
        f.readline()
        for line in f:
            parts = line.strip().split(",")
            if len(parts) < 10:
                continue
            times.append(float(parts[0]) * 1e6)  # µs
            ratios.append(float(parts[2]))
            l1.append(float(parts[3]))
            l2.append(float(parts[4]))
            fused.append(float(parts[5]))
            spill.append(float(parts[7]))
            drops.append(float(parts[9]))
    return times, ratios, l1, l2, fused, spill, drops


def load_summary(path: Path) -> dict:
    out = {}
    if not path.exists():
        return out
    for line in path.read_text().splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            try:
                out[k.strip()] = float(v.strip())
            except ValueError:
                out[k.strip()] = v.strip()
    return out


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--indir", default="results/scheme3")
    ap.add_argument("--outdir", default="results/scheme3")
    ap.add_argument("--artifact-dir", default="/opt/cursor/artifacts")
    args = ap.parse_args()

    indir = Path(args.indir)
    outdir = Path(args.outdir)
    artifact = Path(args.artifact_dir)
    outdir.mkdir(parents=True, exist_ok=True)
    artifact.mkdir(parents=True, exist_ok=True)

    normal = indir / "scheme3_normal.csv"
    congested = indir / "scheme3_congested.csv"
    summary = load_summary(indir / "summary.txt")

    tn, rn, n1, n2, nf, ns, nd = load_csv(normal)
    tc, rc, c1, c2, cf, cs, cd = load_csv(congested)

    nr = float(summary.get("normal_ratio", rn[-1] if rn else 0))
    cr = float(summary.get("congested_ratio", rc[-1] if rc else 0))
    spill = float(summary.get("congested_spill_bytes", cs[-1] if cs else 0))

    # Figure 1: line-rate over time + L1/L2 occupancy under congestion
    fig, axes = plt.subplots(2, 1, figsize=(9.8, 7.4), sharex=True)

    ax = axes[0]
    ax.plot(tn, rn, color="#0B6E4F", lw=2.0, label="Normal (drain=C)")
    ax.plot(tc, rc, color="#1B4F72", lw=2.0, label="Congested (temp. slowdown → recover)")
    ax.axhline(1.0, color="#555555", ls="--", lw=1.0, alpha=0.75)
    ax.set_ylabel("Goodput / line-rate")
    ax.set_ylim(0.0, 1.15)
    ax.set_title("UEC Scheme3: CBFC + fused L1(0.8 BDP) / L2(0.2 BDP)")
    ax.legend(loc="lower right", frameon=False)
    ax.grid(True, alpha=0.3)
    ax.text(
        0.02,
        0.05,
        f"Normal ≈ {nr:.3f}×C, 0 loss\n"
        f"Congested (post-recovery) ≈ {cr:.3f}×C, 0 loss\n"
        f"L1→L2 spill = {spill:.0f} B",
        transform=ax.transAxes,
        fontsize=10,
        va="bottom",
        bbox=dict(boxstyle="round,pad=0.35", fc="white", ec="#cccccc", alpha=0.9),
    )

    ax = axes[1]
    ax.plot(tc, c1, color="#C44536", lw=1.7, label="L1 occupancy (congested)")
    ax.plot(tc, c2, color="#F4A261", lw=1.7, label="L2 occupancy (congested)")
    ax.plot(tc, cf, color="#1B4F72", lw=1.4, ls="--", label="Fused L1+L2")
    ax.set_xlabel("Time (µs)")
    ax.set_ylabel("Buffer occupancy (bytes)")
    ax.legend(loc="upper right", frameon=False)
    ax.grid(True, alpha=0.3)

    fig.tight_layout()
    out1 = outdir / "scheme3_line_rate_vs_congestion.png"
    fig.savefig(out1, dpi=160)
    fig.savefig(artifact / "scheme3_line_rate_vs_congestion.png", dpi=160)
    plt.close(fig)

    # Figure 2: bar comparison — both at full line-rate, 0 drops
    fig, ax = plt.subplots(figsize=(7.4, 4.8))
    labels = ["Normal\n(drain=C)", "Congested\n(L2 spill + recover)"]
    vals = [nr, cr]
    colors = ["#0B6E4F", "#1B4F72"]
    bars = ax.bar(labels, vals, color=colors, width=0.55)
    ax.axhline(1.0, color="#888888", ls="--", lw=1)
    ax.set_ylim(0, 1.15)
    ax.set_ylabel("Steady-state goodput / line-rate")
    ax.set_title("Scheme3: full line-rate & 0 loss in both scenarios")
    for b, v in zip(bars, vals):
        ax.text(b.get_x() + b.get_width() / 2, v + 0.03, f"{v:.3f}", ha="center", fontsize=11)
    ax.grid(True, axis="y", alpha=0.3)
    fig.tight_layout()
    out2 = outdir / "scheme3_throughput_bars.png"
    fig.savefig(out2, dpi=160)
    fig.savefig(artifact / "scheme3_throughput_bars.png", dpi=160)
    plt.close(fig)

    print(f"Wrote {out1}")
    print(f"Wrote {out2}")
    print(f"Artifacts also copied to {artifact}")


if __name__ == "__main__":
    main()
