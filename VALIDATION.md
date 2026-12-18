# Validation

## SPLADE-0.1M

The [run record](validation/splade-0.1m.json) covers all 100,000 base rows
and all 6,980 development queries. The files match the SHA-256 hashes in
the [download manifest](configs/datasets.json). The run used k = 50,
k_max = 100, ell = 24, delta_h = 0.2 and seed 20261007.

| Measurement | Local implementation | Manuscript, Table IV |
| --- | ---: | ---: |
| Recall@50 | 0.985728 | 0.9724 |
| QPS | 113.49 | 1,460.65 |
| Index time (s) | 144.38 | 22.83 |
| Index space (GB) | 0.15846 | 0.1415 |

The local build used GCC 16.2 in Release mode on Windows x64 with an
AMD Ryzen 7 8845H. Two versions ran concurrently to compare their rankings.
Search used one thread per process. Local times are diagnostic only.
The manuscript reports a Xeon server experiment. The local index size
estimates retained payload and excludes original CSR arrays, allocator
overhead and build buffers. The paper's performance has not been reproduced.

### Checks

- The previous and optimized builds produced identical CSV bytes, including
  query numbers, ranks, document numbers, scores and search counters.
- The independent NumPy checker accumulated exact inner products by
  coordinate and checked all 349,000 returned scores. It found
  344,019 hits in the exact top 50, resolving ties by row number.
- The selected index had K = 56, B = 903 and 47 to 149 tables per cluster.
  Early stops occurred on 0 queries. Exhaustive fallback occurred on 0.
- Search visited 56.00 clusters on average. The mean number of rows
  verified per query was 12,019.7, with a median of 11,818.5 and range of
  3,624 to 25,853.

Every query visited all 56 clusters. The stopping rule saved no cluster
visits in this run. Per-cluster filtering still reduced exact verification
to about 12% of the data on average. This is a workload observation.
The small example separately tests a case where early stopping applies.

## Repeat the check

After [compilation](README.md#quick-start), install NumPy and run from the
repository root. Choose an unused output directory.

```bash
python3 scripts/prepare_data.py --scale 0.1M
base=datasets/SPLADE/base_small.csr
queries=datasets/SPLADE/queries.dev.csr
python3 scripts/benchmark.py "$base" "$queries" --out results/all
python3 scripts/check_results.py "$base" "$queries" results/all/full-24-0.2.csv --metrics results/all/full-24-0.2.json
```

The independent checker supports static data only. The C++ evaluator
also handles updates. Exact evaluation is excluded from the QPS timer.

## Additional coverage

CTest checks search, updates, invalid input, the example and the three
experiment grids on synthetic data. With NumPy installed, run
`python3 tests/validation.py build/cabs` to check ties, zero queries,
missing rows, extra rows, score errors and incorrect recall reports.

For SPLADE-1M the [input estimate](validation/splade-1m-inputs.json)
covers the CSR, expected encoding payload and intersection cache only.
The 1M build, larger collections, external baselines and matched recall
experiments remain unverified.
