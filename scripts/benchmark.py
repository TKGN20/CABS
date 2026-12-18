"""Run CABS on a shared query file and preserve commands, hashes and raw results."""
import argparse
import csv
import hashlib
import json
import platform
import subprocess
from pathlib import Path

def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1048576), b""):
            h.update(chunk)
    return h.hexdigest()

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("base", type=Path)
    p.add_argument("queries", type=Path)
    p.add_argument("--binary", type=Path, default=Path("build/cabs.exe" if platform.system()=="Windows" else "build/cabs"))
    p.add_argument("--out", required=True, type=Path)
    p.add_argument("--study", choices=["default","ell","delta","ablation"], default="default")
    p.add_argument("--limit", type=int)
    p.add_argument("--samples", type=int, default=16)
    p.add_argument("--max-k", type=int, default=64)
    p.add_argument("--seed", type=int, default=20261007)
    p.add_argument("--k", type=int, default=50)
    p.add_argument("--rank", type=int, default=100)
    a=p.parse_args()
    with a.base.open("rb") as stream:
        delta=0.2 if int.from_bytes(stream.read(8),"little")<=1000000 else 0.1
    studies={
        "default":[(24,delta,"full")],
        "ell":[(x,delta,"full") for x in (4,8,12,16,24,32,40,64)],
        "delta":[(24,x,"full") for x in (0.01,0.05,0.1,0.2,0.3,0.4)],
        "ablation":[(24,delta,x) for x in ("full","no-idf","no-spillover","shared-m","global")]
    }
    hashes={key:digest(path) for key,path in (("base",a.base),("queries",a.queries),("binary",a.binary))}
    a.out.mkdir(exist_ok=False,parents=True)
    meta={"platform":platform.platform(),"sha256":hashes,"runs":[]}
    failed=False
    with (a.out/"summary.csv").open("w",newline="",encoding="utf8") as table:
        writer=None
        for ell,dh,variant in studies[a.study]:
            name=f"{variant}-{ell}-{dh}"
            print(name,flush=True)
            output=a.out/(name+".json")
            cmd=[str(x) for x in (a.binary.resolve(),a.base,a.queries,a.k,a.rank,a.samples,
                 a.max_k,ell,dh,a.seed,"--variant",variant,"--metrics",output,"--evaluate")]
            if a.limit is not None:
                cmd.extend(["--limit",str(a.limit)])
            with (a.out/(name+".csv")).open("wb") as scores,(a.out/(name+".log")).open("wb") as log:
                code=subprocess.run(cmd,stdout=scores,stderr=log).returncode
            meta["runs"].append({"command":cmd,"exit":code})
            (a.out/"manifest.json").write_text(json.dumps(meta,indent=2),encoding="utf8")
            if code:
                failed=True
                continue
            result=json.loads(output.read_text())
            if writer is None:
                writer=csv.DictWriter(table,fieldnames=list(result))
                writer.writeheader()
            writer.writerow(result)
            table.flush()
    if failed:
        raise SystemExit("Some runs failed. Check the logs and manifest.")

if __name__=="__main__":
    main()
