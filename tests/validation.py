"""Exercise optional NumPy tools, including incomplete and corrupted rankings."""
import csv
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
python = sys.executable
binary = Path(sys.argv[1]).resolve()


def write(path, rows):
    indices, values, ptr = [], [], [0]
    for row in rows:
        for i, value in enumerate(row):
            if value:
                indices.append(i)
                values.append(value)
        ptr.append(len(indices))
    n, nz = len(rows), len(indices)
    path.write_bytes(struct.pack("<QQQ", n, 2, nz)
                     + struct.pack(f"<{n+1}Q", *ptr)
                     + struct.pack(f"<{nz}i", *indices)
                     + struct.pack(f"<{nz}f", *values))


def run(*args, error=None):
    proc = subprocess.run(args, capture_output=True, text=True)
    if error is None:
        if proc.returncode:
            raise RuntimeError(proc.stderr)
    elif not proc.returncode or error not in proc.stderr:
        raise RuntimeError(f"Expected {error}, got {proc.stderr}")
    return proc.stdout


with tempfile.TemporaryDirectory() as folder:
    dest = Path(folder)
    base, queries, ranking = [dest / name for name in ("base.csr", "q.csr", "out.csv")]
    write(base, [(1, 0)] * 4 + [(0, 1)] * 4)
    write(queries, [(1, 0), (0, 1), (0, 0)])
    info = json.loads(run(python, root / "scripts/estimate_memory.py", base))
    assert info["expected_slots_per_row"] == 24
    assert info["csr_bytes"] == base.stat().st_size
    lines = run(binary, base, queries, "2", "2", "8", "2", "4", "--evaluate").splitlines()
    command = [python, root / "scripts/check_results.py", base, queries, ranking, "--k", "2"]
    ranking.write_text("\n".join(lines))
    assert "6 scores checked, 6 hits" in run(*command)
    metrics = dest / "metrics.json"
    meta = {"K": 2, "stopped": 2, "fallback": 1, "k": 2, "queries": 3, "active": 8, "Recall@2": 1}
    metrics.write_text(json.dumps(meta))
    run(*command, "--metrics", metrics)
    meta["Recall@2"] = 0.9
    metrics.write_text(json.dumps(meta))
    run(*command, "--metrics", metrics, error="Metrics recall disagrees")
    run(*command, "--limit", "2", error="Unexpected extra results")
    ranking.write_text("\n".join(lines[:-2]))
    run(*command, error="Missing results")
    assert "4 scores checked, 4 hits" in run(*command, "--limit", "2")
    rows = list(csv.reader(lines))
    rows[1][3] = "0.1"
    with ranking.open("w", newline="") as f:
        csv.writer(f).writerows(rows)
    run(*command, error="AssertionError")

    # Exact tie at the kth score and a query with two nonzero coordinates.
    write(base, [(1, 0), (0, 1), (1, 1), (0, 0.25)])
    write(queries, [(0.5, 0.5)])
    ranking.write_text("query,rank,document,score\n0,1,2,1\n0,2,0,0.5\n")
    assert "2 scores checked, 2 hits" in run(*command)
    ranking.write_text("query,rank,document,score\n0,1,2,1\n0,2,1,0.5\n")
    assert "2 scores checked, 1 hits" in run(*command)
