"""Create two groups of sparse vectors and verify the CLI results."""
import csv
import io
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def write(path, axes):
    n = len(axes)
    path.write_bytes(struct.pack("<QQQ", n, 2, n)
                     + struct.pack(f"<{n+1}Q", *range(n+1))
                     + struct.pack(f"<{n}i", *axes)
                     + struct.pack(f"<{n}f", *([1.0]*n)))


def check(exe, base, queries, folder, label, expected, operations=None):
    metrics = folder / (label + ".json")
    cmd = [exe, base, queries, "2", "2", "8", "2", "4",
           "--evaluate", "--metrics", metrics]
    if operations:
        cmd.extend(["--operations", operations])
    result = subprocess.run(cmd, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr)
    rows = list(csv.DictReader(io.StringIO(result.stdout)))
    actual = [(int(x["query"]), int(x["rank"]), int(x["document"]), float(x["score"]))
              for x in rows]
    reference = [(q, rank, doc, 1.0) for q, docs in enumerate(expected)
                 for rank, doc in enumerate(docs, 1)]
    summary = json.loads(metrics.read_text())
    if actual != reference or summary["Recall@2"] != 1:
        raise RuntimeError(f"{label}: unexpected results {actual}")
    print(f"{label}: K={summary['K']}, B={summary['B']}, tables={summary['m']}, "
          f"Recall@2={summary['Recall@2']:.2f}")
    for q in range(len(expected)):
        print(f"  Query {q}: {[doc for i, _, doc, _ in actual if i == q]}")


with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    base, queries = folder / "base.csr", folder / "queries.csr"
    write(base, [0] * 4 + [1] * 4)
    write(queries, [0, 1])
    exe = sys.argv[1] if len(sys.argv) > 1 else "build/cabs"
    check(exe, base, queries, folder, "Before", [[0, 1], [4, 5]])
    ops = folder / "operations.txt"
    ops.write_text("insert 0:1\ndelete 0\nupdate 1 0:1\nrefresh\n")
    check(exe, base, queries, folder, "After", [[2, 3], [4, 5]], ops)
