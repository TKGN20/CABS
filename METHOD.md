# How CABS selects and verifies candidates

The section numbers refer to the manuscript. The index uses data rows for
parameter selection. Search queries do not enter the build.

## Building the index

1. **Encoding (IV-A).** [Adaptive SOS](include/cabs/sketch/adaptive_sos.hpp)
   allocates a total of d × ell positions. Each dimension gets at least one.
   IDF weights and largest remainders distribute the remaining positions.
   Data use a common scale. A query uses its own scale and the same encoding
   configuration. The resulting sets contain the positions of the ones.
2. **Candidate budget (IV-E).** Start B at k_max. For each sampled data row,
   exclude itself and find the row at rank k_max by exact inner product.
   If their encoding overlap is positive, rank that row by the number of
   shared positions. Increase B to the largest such rank seen. Ties favor
   smaller row numbers. This step uses actual overlap, before MinHash.
3. **Partitioning (IV-B).** For each K from 1 to maxK,
   [spherical K-means](include/cabs/clustering/spherical_partition.hpp)
   assigns a primary cluster. A row may also enter its second closest
   cluster if its angle is within that cluster's original radius.
4. **Local tables (IV-C).** Within each expanded cluster, sample without
   replacement. For each sample find its local neighbor at rank k_max,
   again excluding itself. Average the Jaccard similarities of these pairs,
   including zeros. For mean J in (0, 1), use
   `m = ceil(log(delta_h) / log(1 - J))`. Use one table for J = 1.
   The sampled mean is an estimate. The collision guarantee applies to
   pairs meeting the threshold. The implementation uses seeded 64-bit
   ranks to simulate random permutations.
5. **Choosing K (IV-E).** For each global sample, sum
   `1 - (1 - Jaccard(sample, row))^m` over each expanded cluster,
   excluding the sample itself. Average these sums across samples for
   each cluster. Choose the first K for which every average is at most B.
   [Build the local indexes](include/cabs/minhash/local_index.hpp) for that K.

[The builder](include/cabs.hpp) skips infeasible partitions, including those
with an unavailable local rank or a zero local mean. If no K qualifies,
inspect the build log. Increase maxK for a budget failure or use a smaller
rank for a small collection. Changing a parameter changes the experiment.
A memory guard can also reject a large table allocation.

## Searching (IV-D)

Visit clusters by decreasing cosine similarity to the center. For a row
with collision fraction p, estimate overlap as
`p / (1 + p) * (query set size + row set size)`. Keep up to B active
candidates per cluster by this estimate. Verify each retained row only
once by exact inner product, even when it occurs in two clusters.

Once k rows have been verified, stop if the largest upper bound among
unvisited clusters is strictly below the current kth score. The bound
addresses unvisited clusters. Rows filtered inside visited clusters can
still be missed. If fewer than k rows survive, scan all active rows.
The requested result count k and the build rank k_max have separate roles.

### Implementation costs

The builder sorts the nonempty (signature, row) pairs for each table and
stores offsets for occupied buckets. For each query, a dense array stores
the query weights and two arrays track collisions and verification by row.
Preparing this scratch space takes time and space proportional to the
dimension plus the number of allocated rows, including inactive rows.
Each cluster resets only the counts it touched.

When a cluster has at most B candidates, all are retained. Otherwise,
`std::nth_element` selects B by estimated overlap, breaking ties by row
number. A heap keeps the best k verified scores, with the worst retained
score at the root. Exact scores use double precision.

## Maintenance

[Operations](include/maintenance.hpp) are read one per line. Row and column
numbers start at zero. Use ascending column numbers and positive weights.

| Operation | Effect |
| --- | --- |
| `insert 0:1 1:0.5` | Append a vector, find its clusters, update their bounds and index its nonempty encoding. |
| `delete 0` | Mark row 0 inactive. Its old bucket entries are ignored. |
| `update 1 1:1` | Insert a replacement, then retire row 1 after insertion succeeds. |
| `refresh` | Rebuild from active rows and recompute the parameters. |

Between refreshes, centers, encoding configuration and hash functions stay
fixed. A new weight above the current data scale requires rebuilding from
a revised input file. Deletions may leave loose bounds until refresh.

## Experimental variants

The names below specify exactly what this implementation changes.

| Variant | Change from full CABS |
| --- | --- |
| no-idf | Use ell positions for each dimension. |
| no-spillover | Keep primary membership only. |
| shared-m | Use the largest local table count for all clusters and check the budget again. |
| global | Use one index over all rows and bypass the per-cluster feasibility test on expected counts. |

The maximum used by shared-m is an implementation choice. Each variant
rebuilds its index, so the selected K and other derived values can change.
