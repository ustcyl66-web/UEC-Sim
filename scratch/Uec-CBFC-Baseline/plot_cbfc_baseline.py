#!/usr/bin/env python3
"""Plot baseline CBFC fixed equal-buffer verification results."""

from __future__ import annotations

import argparse
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


def load_summary(path: Path) -> dict:
    out = {}
    if not path.exists():
        return out
    for line in path.read_text().splitlines():
        if "=" not in line:
            continue
        k, v = line.split("=", 1)
        try:
            out[k.strip()] = float(v.strip())
        except ValueError:
            out[k.strip()] = v.strip()
    return out


def apply_large_fonts() -> None:
    plt.rcParams.update(
        {
            "font.size": 16,
            "axes.titlesize": 20,
            "axes.labelsize": 17,
            "xtick.labelsize": 15,
            "ytick.labelsize": 15,
            "legend.fontsize": 14,
        }
    )


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--indir", default="results/cbfc-baseline")
    ap.add_argument("--outdir", default="results/cbfc-baseline")
    ap.add_argument("--artifact-dir", default="/opt/cursor/artifacts")
    args = ap.parse_args()

    apply_large_fonts()
    indir = Path(args.indir)
    outdir = Path(args.outdir)
    artifact = Path(args.artifact_dir)
    outdir.mkdir(parents=True, exist_ok=True)
    artifact.mkdir(parents=True, exist_ok=True)

    s = load_summary(indir / "summary.txt")
    n_ports = int(s.get("num_ports", 512))
    line_rate_ports = int(s.get("line_rate_port_count", 0))
    per_port_gbps = float(s.get("per_port_goodput_bps", 0.0)) / 1e9
    per_port_line_gbps = float(s.get("line_rate_bps", 400e9)) / 1e9
    agg_tbps = float(s.get("aggregate_goodput_bps", 0.0)) / 1e12
    agg_line_tbps = float(s.get("aggregate_line_rate_bps", 0.0)) / 1e12
    ratio = float(s.get("per_port_ratio", 0.0))
    buf_mib = float(s.get("per_port_buffer_bytes", 0.0)) / 1e6
    bdp_mib = float(s.get("bdp_bytes", 0.0)) / 1e6

    # Figure 1: ports achieving line-rate (expect 0)
    fig, ax = plt.subplots(figsize=(8.8, 6.0))
    labels = ["Achieves\nline-rate", "Below\nline-rate"]
    vals = [line_rate_ports, n_ports - line_rate_ports]
    colors = ["#0B6E4F", "#C44536"]
    bars = ax.bar(labels, vals, color=colors, width=0.55)
    ax.set_ylabel("Number of ports")
    ax.set_ylim(0, max(n_ports * 1.15, 1))
    ax.set_title(
        f"Baseline CBFC fixed buffer: line-rate ports = {line_rate_ports}/{n_ports}"
    )
    for b, v in zip(bars, vals):
        ax.text(
            b.get_x() + b.get_width() / 2,
            v + n_ports * 0.02,
            str(v),
            ha="center",
            fontsize=18,
            fontweight="bold",
        )
    ax.text(
        0.02,
        0.95,
        f"512×400G, 480 MB total, 2 km\n"
        f"per-port buf={buf_mib:.3f} MB < BDP={bdp_mib:.3f} MB",
        transform=ax.transAxes,
        va="top",
        fontsize=14,
        bbox=dict(boxstyle="round,pad=0.4", fc="white", ec="#cccccc", alpha=0.92),
    )
    ax.grid(True, axis="y", alpha=0.3)
    fig.tight_layout()
    out1 = outdir / "cbfc_baseline_line_rate_ports.png"
    fig.savefig(out1, dpi=160)
    fig.savefig(artifact / "cbfc_baseline_line_rate_ports.png", dpi=160)
    plt.close(fig)

    # Figure 2: actual throughput vs line-rate
    fig, axes = plt.subplots(1, 2, figsize=(12.5, 5.8))

    ax = axes[0]
    labels = ["Actual", "Line-rate"]
    vals = [per_port_gbps, per_port_line_gbps]
    colors = ["#1B4F72", "#888888"]
    bars = ax.bar(labels, vals, color=colors, width=0.55)
    ax.set_ylabel("Per-port goodput (Gbps)")
    ax.set_title(f"Per-port throughput ({ratio:.3f}×C)")
    ax.set_ylim(0, per_port_line_gbps * 1.2)
    for b, v in zip(bars, vals):
        ax.text(
            b.get_x() + b.get_width() / 2,
            v + per_port_line_gbps * 0.03,
            f"{v:.1f}",
            ha="center",
            fontsize=16,
            fontweight="bold",
        )
    ax.grid(True, axis="y", alpha=0.3)

    ax = axes[1]
    labels = ["Actual", "Line-rate"]
    vals = [agg_tbps, agg_line_tbps]
    bars = ax.bar(labels, vals, color=colors, width=0.55)
    ax.set_ylabel("Aggregate goodput (Tbps)")
    ax.set_title(f"Aggregate throughput ({n_ports} ports)")
    ax.set_ylim(0, agg_line_tbps * 1.2)
    for b, v in zip(bars, vals):
        ax.text(
            b.get_x() + b.get_width() / 2,
            v + agg_line_tbps * 0.03,
            f"{v:.2f}",
            ha="center",
            fontsize=16,
            fontweight="bold",
        )
    ax.grid(True, axis="y", alpha=0.3)

    fig.suptitle(
        "Baseline CBFC (fixed equal buffer): actual throughput below line-rate",
        fontsize=18,
        y=1.02,
    )
    fig.tight_layout()
    out2 = outdir / "cbfc_baseline_throughput.png"
    fig.savefig(out2, dpi=160, bbox_inches="tight")
    fig.savefig(artifact / "cbfc_baseline_throughput.png", dpi=160, bbox_inches="tight")
    plt.close(fig)

    print(f"Wrote {out1}")
    print(f"Wrote {out2}")
    print(f"Artifacts also copied to {artifact}")


if __name__ == "__main__":
    main()
