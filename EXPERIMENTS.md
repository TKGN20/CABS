# Experiments

[Build and example](README.md#quick-start)

## Command usage

```bash
./build/cabs --help
./build/cabs base.csr queries.csr 50 100 16 64 24 0.2 20261007 \
  --limit 100 --evaluate --metrics metrics.json > rankings.csv
```

Both file paths are required. Supply the positional parameters in the order
shown below. You can omit trailing values to use their defaults. Choose
`k_max` below the number of active vectors and `k` at most that number.
CABS selects index parameters from data vectors before reading the queries.

| Parameter | Default | Meaning |
| --- | ---: | --- |
| `k` | 50 | Number of results per query |
| `k_max` | 100 | Exact inner product rank used to select a data vector after excluding the sample itself |
| `samples` | 16 | Maximum size of each random sample without replacement |
| `maxK` | 64 | Largest number of clusters to try |
| `ell` | 24 | Base SOS encoding length |
| `delta_h` | 0.2 or 0.1 | Collision failure tolerance, 0.2 up to one million data vectors and 0.1 above |
| `seed` | 20261007 | Positive seed for encoding, sampling, partitioning and hashing |

The sample count, maximum K, seed, four build threads and 15 clustering
iterations are implementation choices. See [method details](METHOD.md)
for parameter selection, stopping and edge cases.

| Option | Effect |
| --- | --- |
| `--limit N` | Use the first N queries. By default all rows are used. |
| `--evaluate` | Compute exact top-k over active rows and report mean Recall@k. |
| `--metrics PATH` | Write the run summary to a new JSON file. |
| `--operations PATH` | Apply updates before searching. |
| `--variant NAME` | Choose full, no-idf, no-spillover, shared-m or global. |

## Dataset

The [download script](scripts/prepare_data.py) checks the file sizes, dimensions
and SHA-256 hashes in the [manifest](configs/datasets.json). See the
[BigANN benchmark](https://github.com/harsha-simhadri/big-ann-benchmarks)
and [MS MARCO terms](https://microsoft.github.io/msmarco/) before use.

```bash
python3 scripts/prepare_data.py --scale 0.1M
# Optional larger collection
python3 scripts/prepare_data.py --scale 1M
```

| Collection | File in datasets/SPLADE | Rows |
| --- | --- | ---: |
| SPLADE-0.1M | base_small.csr | 100,000 |
| SPLADE-1M | base_1M.csr | 1,000,000 |
| Queries | queries.dev.csr | 6,980 |

For other datasets, both files must have the same dimension. Each binary CSR
file stores the following arrays consecutively in little-endian order.

```text
uint64   n, d, nnz
uint64   offsets[n + 1]
int32    indices[nnz]
float32  values[nnz]
```

Offsets start at zero and end at nnz. Use strictly increasing zero-based
coordinates per row and finite nonnegative weights. Each data vector must
contain a positive weight.

Before a larger run, estimate the input and encoding memory with NumPy.

```bash
python3 scripts/estimate_memory.py datasets/SPLADE/base_1M.csr
```

This reads the CSR in chunks. It reports the file size, expected SOS payload
and intersection cache separately. Allow additional space for cluster centers,
hash tables, vector capacities, row metadata and temporary allocations.

## CABS experiments on Linux

Start with a short evaluation. Use a new output directory for each run.

```bash
base=datasets/SPLADE/base_small.csr
queries=datasets/SPLADE/queries.dev.csr
python3 scripts/benchmark.py "$base" "$queries" --limit 100 --out results/check
```

The default build requires more than 100 data vectors. For a smaller
example, see [the eight-vector example](examples/tiny.py).

Figures 5 and 6 vary the base encoding length and the tolerance threshold
on SPLADE-1M and SPLADE-FULL. Table III uses SPLADE-1M. The commands below
use SPLADE-1M. To run the sensitivity studies on SPLADE-FULL, supply its
base and query files. Exact evaluation scans the full
collection for every query. Add `--limit 100` for a shorter check.

```bash
base=datasets/SPLADE/base_1M.csr
queries=datasets/SPLADE/queries.dev.csr
python3 scripts/benchmark.py "$base" "$queries" --study ell --out results/ell
python3 scripts/benchmark.py "$base" "$queries" --study delta --out results/delta
python3 scripts/benchmark.py "$base" "$queries" --study ablation --out results/ablation
```

See the [Table III variant names](METHOD.md#component-ablation-table-iii).
The ablation command reports Recall@50 and QPS for each configuration.
The QPS columns at Recall@50 of 0.94, 0.95 and 0.96 in Table III, the
external baselines and the curves in Fig. 7 require separate experiments.

Each run builds a new index. Check the manifest and logs for failed runs. See [validation scope](VALIDATION.md).

## Results

Read `summary.csv` for the metrics, `manifest.json` for commands and hashes,
and the individual CSV files for exact scores of the returned vectors. Document
and query rows start at zero. Rank starts at one. The flags `stopped` and
`fallback` indicate early stopping and exhaustive verification.

| Metric | Measurement |
| --- | --- |
| Recall@k | Mean fraction of exact top-k rows retrieved, Eq. (6). Null if evaluation is off. |
| QPS | Single-threaded queries divided by search time, excluding exact ground truth and output. |
| IT_seconds | Initial index build, including parameter selection, excluding input loading and subsequent maintenance. |
| IS_GB | Estimated retained index payload in decimal GB. Excludes original vectors, temporary buffers and allocator overhead. |

For an independent check of the static results, install NumPy and run

```bash
python3 scripts/check_results.py datasets/SPLADE/base_small.csr \
  datasets/SPLADE/queries.dev.csr results/check/full-24-0.2.csv --k 50 --limit 100 --metrics results/check/full-24-0.2.json
```

For the full development set, remove `--limit 100` from **both** commands.
The checker requires exactly k results for each expected query. It recomputes
scores from the base file, checks ranking order and validates the reported
recall and counters. See [validation results](VALIDATION.md).

## Dynamic index maintenance

```bash
./build/cabs base.csr queries.csr --operations examples/operations.txt --evaluate > updated.csv
```

The [example operations](examples/operations.txt) require at least two
dimensions and a maximum coordinate of at least 1. The default build
rank requires more than 100 active vectors.
An insert appends a new row. An update replaces a row with a new row number.
Deletion marks the row inactive. Refresh rebuilds the index over active vectors.
Operations are sequential and affect only the current process. See
[maintenance details](METHOD.md#maintenance) for input limits.

## Previous implementation

The [previous source and experiment records](https://github.com/TKGN20/CABS/tree/5b9154306db415bd5cffcec183c9e6fb48258478)
include [SPLADE-0.1M and SPLADE-1M measurements](https://github.com/TKGN20/CABS/tree/5b9154306db415bd5cffcec183c9e6fb48258478/results/measured).
Use that revision's commands and configuration files to interpret those runs.
For the current code, see [validation](VALIDATION.md).
