"""Summarize Vulkan engine counters recorded with COUNT_GPU=1."""
from collections import defaultdict
from pathlib import Path
from statistics import mean
import sys


def report(path):
    counters = defaultdict(list)
    previous = None
    for line in path.read_text().splitlines():
        if not line.startswith("engine "):
            continue
        _, frame, phase, height, mask, api, vertex, fragment = line.split()
        if (phase, height, api) != ("frame", "0", "vk") or int(mask) not in range(4):
            raise ValueError(f"{path}: unexpected sample: {line}")
        if previous is not None and int(frame) != previous + 1:
            raise ValueError(f"{path}: missing or repeated frame after {previous}")
        previous = int(frame)
        counters[int(mask)].append((int(vertex) / 1e6, int(fragment) / 1e6))
    if not counters:
        raise ValueError(f"{path}: no GPU counters")
    print(f"{path}: mean GPU engine time per frame (ms)")
    for mask, label in enumerate(("idle", "upper", "lower", "both")):
        if mask in counters:
            vertex, fragment = zip(*counters[mask])
            print(f"{label:5} {len(vertex):5} samples  vertex {mean(vertex):7.3f}  "
                  f"fragment {mean(fragment):7.3f}")


if __name__ == "__main__":
    if not sys.argv[1:]:
        raise SystemExit("usage: gpu-report.py APP.LOG ...")
    for name in sys.argv[1:]:
        report(Path(name))
