"""Estimate resident build inputs before running CABS. Requires NumPy."""
import argparse
import json
from pathlib import Path

import numpy as np


def inspect(path, ell, samples):
    with path.open("rb") as f:
        n, d, nz = map(int, np.fromfile(f, "<u8", 3))
    if not n or not d or not nz or path.stat().st_size != 32 + 8 * (n + nz):
        raise ValueError("Invalid CSR file")
    if min(ell, samples) < 1 or d * ell >= 2**32 - 1:
        raise ValueError("Invalid encoding length or sample count")
    pos = 32 + n * 8
    cols = np.memmap(path, mode="r", offset=pos, dtype="<i4", shape=(nz,))
    vals = np.memmap(path, mode="r", offset=pos + 4*nz, dtype="<f4", shape=(nz,))
    # Sorted unique coordinates per row, as required by the CLI.
    df = np.zeros(d, dtype=np.int64)
    sums = np.zeros(d, dtype=np.float64)
    scale = 0.0
    for start in range(0, nz, 1_000_000):
        c = cols[start:start+1_000_000]
        v = vals[start:start+1_000_000]
        if c.min() < 0 or c.max() >= d or not np.isfinite(v).all() or v.min() < 0:
            raise ValueError("Invalid CSR payload")
        scale = max(scale, float(v.max()))
        df += np.bincount(c[v > 0], minlength=d)
        sums += np.bincount(c, weights=v, minlength=d)
    if not scale:
        raise ValueError("No positive weights")
    weights = np.zeros(d)
    weights[df > 0] = 1 + np.log(n / df[df > 0])
    target = 1 + d * (ell - 1) * weights / weights.sum()
    lengths = np.floor(target).astype(np.int64)
    remaining = int(d * ell - lengths.sum())
    lengths[np.argsort(lengths - target, kind="stable")[:remaining]] += 1
    expected = float(lengths @ sums) / scale
    # Cache allocation mirrors include/cabs.hpp. This excludes tables and centroids.
    cells = n * min(samples, n)
    cache = cells * 4 if cells <= 64_000_000 else 0
    return {"rows": n, "dimensions": d, "nnz": nz, "ell": ell,
            "csr_bytes": path.stat().st_size, "expected_slots_per_row": expected / n,
            "expected_sketch_payload_bytes": round(4 * expected),
            "intersection_cache_bytes": cache}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("--ell", type=int, default=24)
    parser.add_argument("--samples", type=int, default=16)
    args = parser.parse_args()
    print(json.dumps(inspect(args.base, args.ell, args.samples), indent=2))
