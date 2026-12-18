"""Check the current validation summary and the four archived measurement sets."""
import gzip
import hashlib
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def require(condition, message):
    if not condition:
        raise ValueError(message)


def current():
    data = read(ROOT / "validation/splade-0.1m.json")
    files = read(ROOT / "configs/datasets.json")["files"]
    metrics, check = data["metrics"], data["check"]
    for name, key in [("base_small.csr", "base"), ("queries.dev.csr", "queries")]:
        require(data["sha256"][key] == files[name]["sha256"], name)
    require(metrics["queries"] == files["queries.dev.csr"]["rows"], "Query count")
    require(metrics["active"] == files["base_small.csr"]["rows"], "Base size")
    require(len(metrics["m"]) == metrics["K"] and min(metrics["m"]) > 0, "Table counts")
    require(check["returned"] == metrics["queries"] * metrics["k"], "Result count")
    recall = check["hits"] / check["returned"]
    require(math.isclose(recall, metrics["Recall@50"], abs_tol=1e-12), "Recall mismatch")


def historical():
    old = ROOT / "results/measured"
    runs = ROOT / "results/engineering"
    for folder in (old / "splade-0.1m", old / "splade-1m",
                   runs / "cache_20261022", runs / "review_1m_20261022"):
        hashes = read(folder / "artifact_manifest.json")["sha256"]
        for name, digest in hashes.items():
            require(Path(name).name == name, "Invalid member name")
            actual = hashlib.sha256((folder / name).read_bytes()).hexdigest()
            require(actual == digest, f"Checksum mismatch: {folder.name}/{name}")
    for name in ("ground_truth.csv.gz", "retrieved.csv.gz"):
        with gzip.open(old / "splade-1m" / name) as a, gzip.open(runs / "review_1m_20261022" / name) as b:
            require(a.read() == b.read(), f"Historical 1M rankings differ: {name}")


if __name__ == "__main__":
    current()
    historical()
    print("Current validation summary and archived measurements checked.")
