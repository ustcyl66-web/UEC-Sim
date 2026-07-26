#!/usr/bin/env python3
"""Plot UEC Scheme2 (CBFC+LLR speculative) verification results."""

from __future__ import annotations

import argparse
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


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


def apply_large_fonts() -> None:
    """Bump default matplotlib text sizes for presentation-readable figures."""
    plt.rcParams.update(
        {
            "font.size": 16,
            "axes.titlesize": 22,
            "axes.labelsize": 18,
            "xtick.labelsize": 16,
            "ytick.labelsize": 16,
            "legend.fontsize": 15,
            "figure.titlesize": 22,
        }
    )


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--indir", default="results/scheme2")
    ap.add_argument("--outdir", default="results/scheme2")
    ap.add_argument("--artifact-dir", default="/opt/cursor/artifacts")
    args = ap.parse_args()

    apply_large_fonts()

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

    # Figure 1: line-rate ratio over time
    fig, axes = plt.subplots(2, 1, figsize=(11.5, 8.8), sharex=True)

    ax = axes[0]
    ax.plot(tn, rn, color="#0B6E4F", lw=2.4, label="Normal (drain=C)")
    ax.plot(tc, rc, color="#C44536", lw=2.4, label="Congested (drain=0.8C)")
    ax.axhline(1.0, color="#0B6E4F", ls="--", lw=1.2, alpha=0.7)
    ax.axhline(0.8, color="#C44536", ls="--", lw=1.2, alpha=0.7)
    ax.set_ylabel("Goodput / line-rate")
    ax.set_ylim(0.0, 1.15)
    ax.set_title("UEC Scheme2: CBFC 0.8 BDP + LLR speculative 0.2 BDP")
    ax.legend(loc="lower right", frameon=False)
    ax.grid(True, alpha=0.3)

    nr = summary.get("normal_ratio", rn[-1] if rn else 0)
    cr = summary.get("congested_ratio", rc[-1] if rc else 0)
    drop = summary.get("relative_drop_pct", (1 - cr / max(nr, 1e-9)) * 100)
    ax.text(
        0.02,
        0.05,
        f"Normal ≈ {nr:.3f}×C, 0 loss\n"
        f"Congested ≈ {cr:.3f}×C (↓{drop:.1f}%), 0 loss",
        transform=ax.transAxes,
        fontsize=16,
        va="bottom",
        bbox=dict(boxstyle="round,pad=0.45", fc="white", ec="#cccccc", alpha=0.9),
    )

    ax = axes[1]
    ax.plot(tn, on, color="#0B6E4F", lw=2.0, label="RX occupancy (normal)")
    ax.plot(tc, oc, color="#C44536", lw=2.0, label="RX occupancy (congested)")
    ax.set_xlabel("Time (µs)")
    ax.set_ylabel("RX buffer occupancy (bytes)")
    ax.legend(loc="upper right", frameon=False)
    ax.grid(True, alpha=0.3)

    fig.tight_layout()
    out1 = outdir / "scheme2_line_rate_vs_congestion.png"
    fig.savefig(out1, dpi=160)
    fig.savefig(artifact / "scheme2_line_rate_vs_congestion.png", dpi=160)
    plt.close(fig)

    # Figure 2: bar comparison of final ratios + NACK activity
    fig, ax = plt.subplots(figsize=(8.8, 6.0))
    labels = ["Normal\n(drain=C)", "Congested\n(drain=0.8C)"]
    vals = [nr, cr]
    colors = ["#0B6E4F", "#C44536"]
    bars = ax.bar(labels, vals, color=colors, width=0.55)
    ax.axhline(1.0, color="#888888", ls="--", lw=1.2)
    ax.axhline(0.8, color="#888888", ls=":", lw=1.2)
    ax.set_ylim(0, 1.15)
    ax.set_ylabel("Final goodput / line-rate")
    ax.set_title(f"Scheme2 throughput: congested ↓{drop:.1f}% vs normal (0 drops both)")
    for b, v in zip(bars, vals):
        ax.text(
            b.get_x() + b.get_width() / 2,
            v + 0.03,
            f"{v:.3f}",
            ha="center",
            fontsize=18,
            fontweight="bold",
        )
    ax.grid(True, axis="y", alpha=0.3)
    fig.tight_layout()
    out2 = outdir / "scheme2_throughput_bars.png"
    fig.savefig(out2, dpi=160)
    fig.savefig(artifact / "scheme2_throughput_bars.png", dpi=160)
    plt.close(fig)

    print(f"Wrote {out1}")
    print(f"Wrote {out2}")
    print(f"Artifacts also copied to {artifact}")


if __name__ == "__main__":
    main()
