"""Check static CABS results against exact scores computed independently with NumPy."""
import argparse
import csv
import json
import math
from itertools import islice
from pathlib import Path

import numpy as np


def load(path):
    with path.open("rb") as stream:
        n, d, nz = map(int, np.fromfile(stream, "<u8", 3))
        if not n or not d or path.stat().st_size != 32 + 8 * (n + nz):
            raise ValueError("Invalid CSR size")
        ptr = np.fromfile(stream, "<u8", n + 1).astype(np.int64)
        cols = np.fromfile(stream, "<i4", nz)
        vals = np.fromfile(stream, "<f4", nz)
    if ptr[0] or ptr[-1] != nz or np.any(np.diff(ptr) < 0):
        raise ValueError("Invalid offsets")
    if np.any(cols < 0) or np.any(cols >= d) or not np.isfinite(vals).all() or np.any(vals < 0):
        raise ValueError("Invalid coordinates or values")
    return n, d, ptr, cols, vals


def postings(d, ptr, cols, vals):
    # Each coordinate has at most one contribution per document.
    order = np.argsort(cols, kind="stable")
    docs = np.repeat(np.arange(len(ptr) - 1, dtype=np.int32), np.diff(ptr))[order]
    offsets = np.r_[0, np.bincount(cols, minlength=d).cumsum()]
    if np.any((np.diff(docs) == 0) & (np.diff(cols[order]) == 0)):
        raise ValueError("Duplicate coordinate")
    return offsets, docs, vals[order]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("base", "queries", "ranking"):
        parser.add_argument(key, type=Path)
    parser.add_argument("--k", type=int, default=50)
    parser.add_argument("--limit", type=int, help="Expected prefix length (default: all queries)")
    parser.add_argument("--metrics", type=Path, help="Also check a CABS metrics JSON file")
    args = parser.parse_args()
    n, d, ptr, cols, vals = load(args.base)
    nq, dq, qp, qc, qv = load(args.queries)
    count = nq if args.limit is None else args.limit
    if d != dq or not 0 < args.k <= n or np.any(np.diff(ptr) <= 0) or not 0 < count <= nq:
        raise ValueError("Invalid dimensions, query count, k or empty data vector")
    offsets, docs, weights = postings(d, ptr, cols, vals)
    del ptr, cols, vals
    scores = np.empty(n, dtype=np.float64)
    total = 0
    traces = []
    with args.ranking.open(newline="", encoding="utf-8-sig") as stream:
        rows = csv.DictReader(stream)
        for i in range(count):
            group = list(islice(rows, args.k))
            if len(group) != args.k:
                raise ValueError(f"Missing results for query {i}")
            if args.metrics:
                fields = ("visited", "verified", "stopped", "fallback")
                trace = tuple(int(group[0][key]) for key in fields)
                if any(tuple(int(r[key]) for key in fields) != trace for r in group):
                    raise ValueError(f"Inconsistent counters for query {i}")
                traces.append(trace)
            scores.fill(0)
            for j in range(qp[i], qp[i+1]):
                col = qc[j]
                sl = slice(offsets[col], offsets[col + 1])
                scores[docs[sl]] += np.multiply(weights[sl], qv[j], dtype=np.float64)
            # Resolve ties at the kth score by ascending row number.
            cutoff = np.partition(scores, n - args.k)[n - args.k]
            high = np.flatnonzero(scores > cutoff)
            ties = np.flatnonzero(scores == cutoff)[:args.k - len(high)]
            best = set(high) | set(ties)
            result = [int(row["document"]) for row in group]
            if len(set(result)) != args.k or min(result) < 0 or max(result) >= n:
                raise ValueError(f"Invalid result set for query {i}")
            if result != sorted(result, key=lambda x: (-scores[x], x)):
                raise ValueError(f"Results out of order for query {i}")
            for rank, row in enumerate(group, 1):
                if int(row["query"]) != i or int(row["rank"]) != rank:
                    raise ValueError("Unexpected row order")
            reported = np.array([float(row["score"]) for row in group])
            np.testing.assert_allclose(reported, scores[result], rtol=1e-11, atol=1e-12)
            total += len(best.intersection(result))
        if next(rows, None) is not None:
            raise ValueError("Unexpected extra results")
    checked = count * args.k
    if args.metrics:
        metrics = json.loads(args.metrics.read_text(encoding="utf8"))
        if (metrics["k"], metrics["queries"], metrics["active"]) != (args.k, count, n):
            raise ValueError("Metrics dimensions disagree with input")
        if "K" in metrics:
            visited, verified, stopped, fallback = np.asarray(traces).T
            if (visited.min() < 0 or visited.max() > metrics["K"]
                    or verified.min() < args.k or verified.max() > n
                    or stopped.sum() != metrics["stopped"] or fallback.sum() != metrics["fallback"]):
                raise ValueError("Counters disagree with metrics")
            print(f"Mean visited: {visited.mean():.2f}, mean verified: {verified.mean():.2f}")
        reported_recall = metrics[f"Recall@{args.k}"]
        if reported_recall is None or not math.isclose(reported_recall, total / checked,
                                                       rel_tol=1e-10, abs_tol=1e-13):
            raise ValueError("Metrics recall disagrees with independent check")
    print(f"{checked} scores checked, {total} hits, Recall@{args.k} = {total/checked:.8f}")


if __name__ == "__main__":
    main()
