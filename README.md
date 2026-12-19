# CABS

**Adaptive Binary Sketching for Approximate Maximum Inner Product Search over Sparse Vectors**

Yang Song, Shuaida He, Yu Gu, and Ge Yu

## Introduction

This repository implements Cluster-Adaptive Binary Sketching (CABS) for
approximate maximum inner product search (AMIPS) over sparse vectors.
CABS uses inverse document frequency (IDF) to assign more SOS bits to
less frequent dimensions. It uses
spherical K-means with boundary spillover to form expanded clusters.
For each query, CABS estimates encoding overlap from local MinHash
collisions, selects candidates in each cluster and ranks the selected
vectors by exact inner product.

## Quick start

Use GCC with C++17 and OpenMP, CMake 3.16+ and Python 3.8+.
The example uses only the Python standard library and generates its own data.

```bash
git clone https://github.com/TKGN20/CABS.git
cd CABS
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
python3 examples/tiny.py
```

The example builds an index over eight vectors, runs two queries and checks
the answers against exhaustive search. It then inserts a vector, deletes
row 0, replaces row 1 and refreshes the index. The first query's top two
rows change from **0, 1** to **2, 3**. The second query still returns **4, 5**.

On Windows, use MinGW-w64 and Ninja in an ASCII path. Add `-G Ninja` to
the CMake configuration command. If you already have the Windows executable, run
`python examples/tiny.py build/cabs.exe`.

## Paper and code

| Section | Implementation |
| --- | --- |
| IV-A | [IDF weights and SOS encoding](include/cabs/sketch/adaptive_sos.hpp) |
| IV-B | [Spherical K-means and boundary spillover](include/cabs/clustering/spherical_partition.hpp) |
| IV-C | [Local MinHash tables](include/cabs/minhash/local_index.hpp) and [table counts](include/cabs.hpp) |
| IV-D | [Candidate selection, exact scoring and stopping](include/cabs.hpp) |
| IV-E | [Sampling and selection of B and K](include/cabs.hpp) |
| IV-F | [Insertion, deletion, update and refresh](include/maintenance.hpp) |
| VI | [Data preparation](scripts/prepare_data.py), [evaluation and ablations](scripts/benchmark.py) and [independent verification](scripts/check_results.py) |

## Search your own data

Use [CSR files](EXPERIMENTS.md#dataset) with the same dimension.
The command below builds the index and evaluates up to 100 queries.
Use a new path for `metrics.json`.

```bash
./build/cabs base.csr queries.csr --limit 100 --evaluate --metrics metrics.json > rankings.csv
```

The defaults are $k=50$, $k_{\max}=100$ and $\ell=24$. The tolerance
$\delta_h$ is 0.2 for up to one million data vectors and 0.1 for larger collections.
For 100 or fewer data vectors, lower [the build rank](EXPERIMENTS.md#command-usage).

## Experiments

Run `(cd build && ctest --output-on-failure)` on Linux for the small tests.
The [experiment guide](EXPERIMENTS.md) covers SPLADE data, command options,
parameter studies and ablations. The [method notes](METHOD.md) explain the
implementation choices.

See [validation](VALIDATION.md) for the local SPLADE-0.1M check.

[MIT license](LICENSE) · Dataset terms apply separately.
