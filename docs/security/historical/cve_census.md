# CVE census: vulnerable-function call depth (C vs Rust)

Frozen, manually curated census of historical coreutils-family vulnerabilities,
each mapped to the function(s) that carry the defect and the **semantic call
depth** of those functions from their program entry point. It supplies the
empirical motivation for depth-guided regeneration (RQ2): if vulnerabilities
concentrate at particular call depths, diversifying those depths removes them
while leaving the rest of the program untouched.

Depth here is the same instrument used elsewhere in the pipeline: the shortest
path from the entry point in the Clang/LLVM/SVF may-call graph for C, and the
RUPTA/MIR call graph for Rust. See
[`../../methodology/semantic_callgraph_methodology.md`](../../methodology/semantic_callgraph_methodology.md)
for the exact definition. The entry point is depth 0.

## Files

| File | Contents |
|---|---|
| `cve_census.csv` | one row per vulnerable **function** (tidy/long form): `cve, language, utility, function, semantic_depth, status, notes` |
| `callgraph_max_depth.csv` | per-executable maximum semantic depth: `executable, language, max_semantic_depth` |
| `build_cve_census.py` | the transcription and the generator for both CSVs and the stats below; re-run it to regenerate |

Source of truth: `CVE_vulnerabilities.xlsx` (the CVE analysis). The transcription
lives in `build_cve_census.py`; the CSVs are generated from it so the two cannot
drift.

## Counting rule

One observation per vulnerable **function** that has an integer depth. Functions
marked **N/A** — a build-system or PAM/platform-configuration defect with no
call-graph location, or a platform the CVE does not reach (e.g. the Windows
`split` writer) — are kept in the census with `status=excluded` and no depth,
and enter no histogram or mean. A function reached at two depths from two
utilities (e.g. `remove_dir` from `rm` and from `mv`) counts once per
(utility, depth).

## Results

Regenerate with `python3 build_cve_census.py`.

| Population | Distinct CVEs | Observed vuln-functions | Excluded (N/A) | Mean vuln-fn depth | Mean executable max depth | Vuln depth / max depth |
|---|---|---|---|---|---|---|
| **C** (GNU coreutils / grep / util-linux / *BSD) | 24 | 29 | 2 | **2.00** | 7.52 | ~27% |
| **Rust** (uutils + uucore) | 45 | 54 | 6 | **6.17** | 11.85 | ~52% |

### Depth histogram — C (vulnerable functions)

```
depth  0:  4  ####
depth  1:  6  ######
depth  2: 10  ##########
depth  3:  4  ####
depth  4:  5  #####
```

Range 0–4. Every C vulnerability sits in the top five layers of the call graph,
most at depth 1–2.

### Depth histogram — Rust (vulnerable functions)

```
depth  2:  4  ####
depth  3: 10  ##########
depth  4:  7  #######
depth  5: 10  ##########
depth  6:  3  ###
depth  7:  2  ##
depth  8:  1  #
depth  9:  8  ########
depth 10:  2  ##
depth 11:  2  ##
depth 12:  3  ###
depth 13:  1  #
depth 14:  1  #
```

Range 2–14, bimodal: a shallow cluster at depth 3–5 and a second cluster at
depth 9+ driven by the shared `uucore` layers (`fsxattr` copy/retrieve/apply at
9–12, the `cp` `linux.rs` clone/sparse-copy family at 8–9, `env`'s quote
splitter at 14).

## Reading the two populations together

- **Rust vulnerabilities sit about three times deeper than C ones** (mean 6.17
  vs 2.00). This is not only because Rust call graphs are deeper overall (mean
  max 11.85 vs 7.52): the vulnerable functions also sit *relatively* deeper
  within their graphs (~52% of max vs ~27%).
- Consequently a depth-guided strategy targets a **narrow shallow band in C**
  (depths 0–4) but a **wider, deeper band in Rust** (a shallow 3–5 cluster plus
  a deep 8–14 tail). The Rust tail is dominated by `uucore`, so regenerating a
  shared library component reaches several utilities' vulnerabilities at once.
- This directly frames the RQ3 cost argument: the depth band you must regenerate
  to cover observed vulnerabilities is small and shallow in C, larger and deeper
  in Rust.

## Known data issues (carried from the source sheet, not silently corrected)

1. **CVE-2014-9471**: the sheet's utility column reads `grep`, but the function
   is `parse_datetime`, the date/touch argument parser. The census records it
   under `date` (depth 1) and `touch` (depth 2) with a note; confirm before
   citing the utility.
2. **Rust histogram in the source sheet** tallied 47 vulnerable functions with
   mean depth 5.45. That tally omits the deeper depths in the multi-function
   rows (CVE-2026-35351 mv at 10/12/13, CVE-2026-35354 fsxattr at 9/11/11/12,
   the CVE-2026-35357/35359 cp families at 8/9) and is off by one at depth 4.
   This census counts all 54 listed functions (mean 6.17). Both means are
   defensible; pick one convention and state it. The per-executable max-depth
   means (7.52 / 11.85) agree exactly with the sheet.
3. **UNRESOLVED cp CVEs** (CVE-2026-35357, CVE-2026-35359): the CVE mapping is
   unresolved but the candidate functions are confirmed; rows are marked in
   `notes`. The platform-specific `other_unix.rs`/`macos.rs` `copy_on_write`
   targets are excluded (N/A off-platform).
4. **N/A entries** excluded from all depth statistics: C — CVE-2009-4135
   (build system), CVE-2008-1946 (PAM); Rust — CVE-2026-35348 (sort),
   CVE-2026-35362 (safe_traversal, platform config), CVE-2026-35376 (chcon),
   and the two off-platform cp targets above.
