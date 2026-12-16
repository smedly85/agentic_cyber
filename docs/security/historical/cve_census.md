# CVE census: call depth of vulnerable functions (C vs Rust)

A hand-curated census of historical vulnerabilities in coreutils-family programs. Each CVE is
mapped to the function(s) with the defect and their call depth from the program's entry
point (depth 0). Depth is measured as in
[semantic_callgraph_methodology.md](../../methodology/semantic_callgraph_methodology.md):
SVF for C, RUPTA/MIR for Rust. The census motivates depth-guided regeneration: if
vulnerabilities cluster at certain depths, rewriting those depths targets them.

| File | Contents |
|---|---|
| `cve_census.csv` | one row per vulnerable function: `cve, language, utility, function, semantic_depth, status, notes` |
| `callgraph_max_depth.csv` | maximum depth per executable |
| `build_cve_census.py` | the transcription of the source spreadsheet; regenerates both CSVs and prints the statistics below |

**Counting rule:**
- Each vulnerable function with a depth counts once per (utility, depth).
- Functions with no call-graph location are kept with `status=excluded` and left out of
  the statistics. That covers build-system and PAM defects, and platforms the CVE doesn't
  reach.

## Results

| Population | CVEs | Vulnerable functions | Excluded | Mean depth | Mean max depth per executable |
|---|---|---|---|---|---|
| C (GNU coreutils, grep, util-linux, BSD) | 24 | 29 | 2 | **2.00** (range 0–4) | 7.52 |
| Rust (uutils, uucore) | 45 | 54 | 6 | **6.17** (range 2–14) | 11.85 |

- **Rust vulnerabilities sit about three times deeper than C ones.** Rust call graphs are
  deeper overall, but the vulnerable functions are also relatively deeper: about 52% of the
  maximum depth, against about 27% in C.
- **C vulnerabilities sit in a narrow, shallow band**, most at depth 1–2.
- **Rust has two clusters:** one at depth 3–5, and a tail at 8–14 driven by shared `uucore`
  code (`fsxattr`, cp's clone/sparse copy, `env`'s quote splitter). Rewriting one shared
  component there reaches several utilities.

Run `python3 build_cve_census.py` for the full histograms.

## Known data issues (kept from the source spreadsheet)

1. **CVE-2014-9471** is listed under `grep` in the spreadsheet, but the function is
   `parse_datetime`. The census records it under `date` (depth 1) and `touch` (depth 2).
2. **The spreadsheet's Rust tally** gives 47 functions with mean depth 5.45. It leaves out
   the deeper functions of multi-function rows. This census counts all 54 (mean 6.17).
3. **CVE-2026-35357 and CVE-2026-35359 (cp):** the CVE mapping is unresolved, but the
   candidate functions are confirmed (see `notes`).
4. **Excluded:**
   - C: CVE-2009-4135, CVE-2008-1946.
   - Rust: CVE-2026-35348, CVE-2026-35362, CVE-2026-35376, and two off-platform cp targets.
