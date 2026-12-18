"""Check the release commands against independently known rankings."""
import csv
import io
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

binary = Path(sys.argv[1]).resolve()
root = Path(__file__).resolve().parents[1]

def write(path, axes):
    n = len(axes)
    path.write_bytes(struct.pack("<QQQ",n,2,n)
                     +struct.pack(f"<{n+1}Q",*range(n+1))
                     +struct.pack(f"<{n}i",*axes)
                     +struct.pack(f"<{n}f",*([1.]*n)))

with tempfile.TemporaryDirectory() as tmp:
    folder=Path(tmp)
    base,query=folder/"data.csr",folder/"q.csr"
    write(base,[0]*4+[1]*4)
    write(query,[0,1])
    cmd=[binary,base,query,"2","2","8","2","4","--evaluate"]
    ops=folder/"events.txt"
    for step,expected in [("delete 0\n",[1,2,4,5]),
                          ("update 0 1:1\ndelete 1\ninsert 0:1\n",[2,3,4,5]),
                          ("delete 0\ninsert 0:1\nupdate 1 0:1\nrefresh\n",[2,3,4,5])]:
        ops.write_text(step)
        run=subprocess.run(cmd+["--operations",ops],capture_output=True,text=True,check=True)
        rows=list(csv.DictReader(io.StringIO(run.stdout)))
        assert [int(row["document"]) for row in rows]==expected
        assert all(float(row["score"])==1 for row in rows)
        assert json.loads(run.stderr.splitlines()[-1])["Recall@2"]==1
    for invalid in ("delete 0\ndelete 0","insert 0:2","update 1 1:1 0:1","invalid"):
        ops.write_text(invalid)
        res=subprocess.run(cmd+["--operations",ops],capture_output=True,text=True)
        assert res.returncode and "operation line" in res.stderr
    for study, expected_runs in [("ablation", 5), ("ell", 8), ("delta", 6)]:
        out = folder / study
        subprocess.run([sys.executable, root / "scripts/benchmark.py", base, query,
                        "--binary", binary, "--out", out, "--k", "2", "--rank", "2",
                        "--samples", "8", "--max-k", "2", "--study", study], check=True)
        rows = list(csv.DictReader((out / "summary.csv").read_text().splitlines()))
        assert len(rows) == expected_runs and all(float(row["Recall@2"]) == 1 for row in rows)
        if study == "ablation":
            assert rows[-1]["K"] == "1"
        manifest = json.loads((out / "manifest.json").read_text())
        assert len(manifest["runs"]) == expected_runs
        assert all(run["exit"] == 0 for run in manifest["runs"])
    base.write_bytes(b"bad")
    assert subprocess.run(cmd,capture_output=True).returncode!=0
