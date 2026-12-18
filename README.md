# CABS

**Adaptive Binary Sketching for Approximate Maximum Inner Product Search over Sparse Vectors**

Yang Song, Shuaida He, Yu Gu, and Ge Yu

Cluster-Adaptive Binary Sketching (CABS) retrieves the top *k* sparse vectors
with the largest inner products. It uses adaptive binary encoding and local
MinHash tables to select candidates, then computes their exact inner products.

## Quick start

Use GCC with C++17 and OpenMP, CMake 3.16+ and Python 3.8+.
The example needs no dataset download or third-party Python packages.
If you already have the source, start with the first CMake command in the repository root.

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
the CMake configuration command. With the Windows package, run only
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

## Experiments

Run `ctest --test-dir build --output-on-failure` for the small tests.
The [experiment guide](EXPERIMENTS.md) covers SPLADE data, command options,
parameter studies and ablations. The [method notes](METHOD.md) explain the
implementation choices.

On SPLADE-0.1M, the [local validation](VALIDATION.md) covered all 6,980
development queries and achieved Recall@50 of 0.985728. The report records
the test conditions and differences from the paper's measurements.

[MIT license](LICENSE) · Dataset terms apply separately.
