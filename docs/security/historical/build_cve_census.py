#!/usr/bin/env python3
"""Build the CVE census artifacts from the hand-transcribed source.

Source of truth: CVE_vulnerabilities.xlsx (Sonja Brown's CVE analysis).
This script holds a faithful transcription of that sheet, expands every
multi-function CVE into one tidy row per (utility, function, depth), and
emits:

  cve_census.csv          one row per vulnerable function (tidy/long form)
  callgraph_max_depth.csv per-executable maximum semantic call depth
  (stats are printed and also written into cve_census.md by hand)

Counting rule for the depth histograms: one observation per *vulnerable
function* that has an integer semantic depth. Functions marked N/A
(build-system, PAM/platform configuration, or a platform the CVE does not
reach, e.g. Windows) are recorded with status=excluded and no depth, and do
not enter any histogram or mean. A function reached at two depths from two
utilities (e.g. remove_dir from rm and mv) counts once per (utility, depth).
"""
from __future__ import annotations
import csv
from collections import Counter
from pathlib import Path

OUT = Path(__file__).resolve().parent

# (cve, language, utility, function, depth|None, status, notes)
# status: "observed" (has integer depth) | "excluded" (N/A, with reason in notes)
ROWS = [
    # ---------------- C population (GNU coreutils / grep / util-linux / *BSD) ----------------
    ("CVE-2026-56392", "C", "unexpand", "unexpand", 1, "observed", ""),
    ("CVE-2026-56391", "C", "uniq", "find_field", 2, "observed", ""),
    ("CVE-2025-5278",  "C", "sort", "begfield", 3, "observed", ""),
    ("CVE-2024-0684",  "C", "split", "line_bytes_split", 1, "observed", ""),
    ("CVE-2017-18018", "C", "chown", "change_file_owner", 2, "observed", ""),
    ("CVE-2017-2616",  "C", "su", "create_watching_parent", 2, "observed", ""),
    ("CVE-2016-2781",  "C", "chroot", "main", 0, "observed", ""),
    ("CVE-2015-4042",  "C", "sort", "keycompare_mb", 3, "observed", ""),
    ("CVE-2015-4041",  "C", "sort", "keycompare_mb", 3, "observed", ""),
    ("CVE-2015-1865",  "C", "rm", "opendirat", 4, "observed", ""),
    # Row 11: sheet utility column read "grep"; parse_datetime is the date/touch
    # argument parser, reached at depth 1 from date and depth 2 from touch.
    ("CVE-2014-9471",  "C", "date", "parse_datetime", 1, "observed",
        "sheet utility column read 'grep'; parse_datetime is the date/touch arg parser"),
    ("CVE-2014-9471",  "C", "touch", "parse_datetime", 2, "observed",
        "sheet utility column read 'grep'; parse_datetime is the date/touch arg parser"),
    ("CVE-2013-0223",  "C", "join", "keycmp", 2, "observed", ""),
    ("CVE-2013-0222",  "C", "uniq", "different", 2, "observed", ""),
    ("CVE-2013-0222",  "C", "uniq", "different_multi", 2, "observed", ""),
    ("CVE-2013-0221",  "C", "sort", "keycompare_mb", 3, "observed", ""),
    ("CVE-2013-0221",  "C", "sort", "getmonth_mb", 4, "observed", ""),
    ("CVE-2009-4135",  "C", "dist-check", "build-system dist-check.mk", None, "excluded",
        "build-system vulnerability; no call-graph depth"),
    ("CVE-2008-1946",  "C", "su", "PAM configuration", None, "excluded",
        "PAM configuration vulnerability; no call-graph depth"),
    ("CVE-2007-4998",  "C", "cp", "copy", 1, "observed", "FreeBSD cp::copy"),
    ("CVE-2005-1039",  "C", "mkdir", "main", 0, "observed", ""),
    ("CVE-2005-1039",  "C", "mkdir", "make_path", 1, "observed", ""),
    ("CVE-2005-1039",  "C", "mkfifo", "main", 0, "observed", ""),
    ("CVE-2005-1039",  "C", "mknod", "main", 0, "observed", ""),
    ("CVE-2003-0854",  "C", "ls", "init_column_info", 2, "observed", ""),
    ("CVE-2003-0853",  "C", "ls", "init_column_info", 2, "observed", ""),
    ("CVE-2015-1345",  "C", "grep", "bmexec_trans", 4, "observed", ""),
    ("CVE-2012-5667",  "C", "grep", "EGexecute", 4, "observed", ""),
    ("CVE-2002-0435",  "C", "rm", "remove_dir", 2, "observed", ""),
    ("CVE-2002-0435",  "C", "mv", "remove_dir", 4, "observed", ""),
    ("CVE-2001-0310",  "C", "sort", "tempname", 1, "observed", ""),

    # ---------------- Rust population (uutils/coreutils + uucore) ----------------
    ("CVE-2021-29934", "Rust", "od", "PartialReader<R>::read", 6, "observed", ""),
    ("CVE-2026-35338", "Rust", "chmod", "Chmoder::chmod", 3, "observed", ""),
    ("CVE-2026-35339", "Rust", "chmod", "Chmoder::chmod", 3, "observed", ""),
    ("CVE-2026-35340", "Rust", "uucore/perms", "ChownExecutor::dive_into", 6, "observed", ""),
    ("CVE-2026-35341", "Rust", "mkfifo", "uumain", 2, "observed", ""),
    ("CVE-2026-35342", "Rust", "mktemp", "Options::from", 3, "observed", ""),
    ("CVE-2026-35343", "Rust", "cut", "cut_fields_newline_char_delim", 5, "observed", ""),
    ("CVE-2026-35344", "Rust", "dd", "BlockWriter::truncate", 5, "observed", ""),
    ("CVE-2026-35345", "Rust", "tail", "Observer::handle_event", 5, "observed", ""),
    ("CVE-2026-35346", "Rust", "comm", "comm", 3, "observed", ""),
    ("CVE-2026-35347", "Rust", "comm", "are_files_identical", 4, "observed", ""),
    ("CVE-2026-35348", "Rust", "sort", "uumain", None, "excluded", "sheet marked N/A"),
    ("CVE-2026-35349", "Rust", "rm", "handle_dir", 4, "observed", ""),
    ("CVE-2026-35350", "Rust", "cp", "copy_attributes", 5, "observed", ""),
    ("CVE-2026-35351", "Rust", "mv", "rename_file_fallback", 10, "observed", ""),
    ("CVE-2026-35351", "Rust", "mv", "copy_file_with_hardlinks_helper", 13, "observed", ""),
    ("CVE-2026-35351", "Rust", "mv", "copy_dir_contents_recursive", 12, "observed", ""),
    ("CVE-2026-35352", "Rust", "mkfifo", "uumain", 2, "observed", ""),
    ("CVE-2026-35353", "Rust", "mkdir", "create_dir", 5, "observed", ""),
    ("CVE-2026-35354", "Rust", "uucore/fsxattr", "copy_xattrs", 9, "observed", "reached from cp"),
    ("CVE-2026-35354", "Rust", "uucore/fsxattr", "copy_xattrs", 12, "observed", "reached from mv"),
    ("CVE-2026-35354", "Rust", "uucore/fsxattr", "retrieve_xattrs", 11, "observed", ""),
    ("CVE-2026-35354", "Rust", "uucore/fsxattr", "apply_xattrs", 11, "observed", "reached from mv"),
    ("CVE-2026-35355", "Rust", "install", "copy_file", 5, "observed", ""),
    ("CVE-2026-35356", "Rust", "install", "standard", 3, "observed", ""),
    ("CVE-2026-35356", "Rust", "install", "copy_file", 5, "observed", ""),
    ("CVE-2026-35357", "Rust", "cp", "linux.rs::clone", 9, "observed", "UNRESOLVED CVE; confirmed function"),
    ("CVE-2026-35357", "Rust", "cp", "linux.rs::sparse_copy_without_hole", 9, "observed", "UNRESOLVED CVE; confirmed function"),
    ("CVE-2026-35357", "Rust", "cp", "linux.rs::sparse_copy", 9, "observed", "UNRESOLVED CVE; confirmed function"),
    ("CVE-2026-35358", "Rust", "cp", "copy_helper", 7, "observed", ""),
    ("CVE-2026-35359", "Rust", "cp", "linux.rs::clone", 9, "observed", "UNRESOLVED CVE; confirmed function"),
    ("CVE-2026-35359", "Rust", "cp", "linux.rs::sparse_copy_without_hole", 9, "observed", "UNRESOLVED CVE; confirmed function"),
    ("CVE-2026-35359", "Rust", "cp", "linux.rs::sparse_copy", 9, "observed", "UNRESOLVED CVE; confirmed function"),
    ("CVE-2026-35359", "Rust", "cp", "linux.rs::copy_stream", 9, "observed", "UNRESOLVED CVE; confirmed function"),
    ("CVE-2026-35359", "Rust", "cp", "linux.rs::copy_on_write", 8, "observed", "UNRESOLVED CVE; confirmed function"),
    ("CVE-2026-35359", "Rust", "cp", "other_unix.rs::copy_on_write", None, "excluded", "platform N/A"),
    ("CVE-2026-35359", "Rust", "cp", "macos.rs::copy_on_write", None, "excluded", "platform N/A"),
    ("CVE-2026-35360", "Rust", "touch", "touch_file", 4, "observed", ""),
    ("CVE-2026-35361", "Rust", "mknod", "mknod", 3, "observed", ""),
    ("CVE-2026-35362", "Rust", "uucore/safe_traversal", "safe_traversal", None, "excluded",
        "not applicable - platform configuration"),
    ("CVE-2026-35363", "Rust", "rm", "path_is_current_or_parent_directory", 5, "observed", ""),
    ("CVE-2026-35364", "Rust", "mv", "rename_file_fallback", 10, "observed", ""),
    ("CVE-2026-35365", "Rust", "mv", "copy_dir_contents_recursive", 12, "observed", ""),
    ("CVE-2026-35366", "Rust", "printenv", "uumain", 2, "observed", ""),
    ("CVE-2026-35367", "Rust", "nohup", "find_stdout", 4, "observed", ""),
    ("CVE-2026-35368", "Rust", "chroot", "set_context", 3, "observed", ""),
    ("CVE-2026-35369", "Rust", "kill", "uu_app", 3, "observed", ""),
    ("CVE-2026-35370", "Rust", "id", "uumain", 2, "observed", ""),
    ("CVE-2026-35371", "Rust", "id", "pretty", 3, "observed", ""),
    ("CVE-2026-35372", "Rust", "ln", "link_files_in_dir", 4, "observed", ""),
    ("CVE-2026-35373", "Rust", "ln", "link_files_in_dir", 4, "observed", ""),
    ("CVE-2026-35374", "Rust", "split", "instantiate_current_writer", 6, "observed",
        "depth 6 on Linux; N/A on Windows"),
    ("CVE-2026-35375", "Rust", "split", "FilenameIterator::next", 5, "observed", ""),
    ("CVE-2026-35376", "Rust", "chcon", "process_file", None, "excluded", "sheet marked N/A"),
    ("CVE-2026-35376", "Rust", "chcon", "change_file_context", None, "excluded", "sheet marked N/A"),
    ("CVE-2026-35377", "Rust", "env", "SplitIterator::split_single_quoted_backslash", 14, "observed", ""),
    ("CVE-2026-35378", "Rust", "expr", "Parser::parse_simple_expression", 7, "observed", ""),
    ("CVE-2026-35379", "Rust", "tr", "Sequence::flatten", 4, "observed", ""),
    ("CVE-2026-35380", "Rust", "cut", "get_delimiters", 3, "observed", ""),
    ("CVE-2026-35381", "Rust", "cut", "cut_fields_newline_char_delim", 5, "observed", ""),
]

# Per-executable maximum semantic call depth (Sheet2).
MAXDEPTH = [
    # (executable, language, max_depth|None)
    ("coreutils-5.0/ls", "C", 6),
    ("coreutils-5.2.1/mkfifo", "C", 7),
    ("coreutils-5.2.1/mknod", "C", 7),
    ("coreutils-8.22/date", "C", 8),
    ("coreutils-8.22/touch", "C", 8),
    ("coreutils-8.25/chroot", "C", 7),
    ("coreutils-8.29/chgrp", "C", 7),
    ("coreutils-8.29/chown", "C", 7),
    ("coreutils-8.4/rm", "C", 7),
    ("coreutils-9.11/unexpand", "C", 10),
    ("coreutils-9.11/uniq", "C", 9),
    ("coreutils-9.4/split", "C", 10),
    ("fileutils-4.1/mv", "C", 7),
    ("fileutils-4.1/rm", "C", 8),
    ("freebsd/4.1.1/sort", "C", 5),
    ("freebsd/5.0/cp", "C", 2),
    ("gnu-coreutils/5.2.1/mkdir", "C", 7),
    ("gnu-coreutils/8.17-7.fc18/join", "C", 7),
    ("gnu-coreutils/8.17-7.fc18/sort", "C", 9),
    ("gnu-coreutils/8.17-7.fc18/uniq", "C", 7),
    ("gnu-coreutils/8.23-9.fc22/sort", "C", 9),
    ("gnu-coreutils/9.7/sort", "C", 8),
    ("gnu-grep/2.10/grep", "C", 9),
    ("gnu-grep/2.21/grep", "C", 9),
    ("util-linux-2.29.1/su", "C", 8),
    ("uutils-0.0.3/od", "Rust", 7),
    ("uutils-0.2.2/chmod", "Rust", 12),
    ("uutils-0.2.2/chgrp", "Rust", 13),
    ("uutils-0.2.2/chown", "Rust", 13),
    ("uutils-0.2.2/mkfifo", "Rust", 12),
    ("uutils-0.2.2/mktemp", "Rust", 9),
    ("uutils-0.2.2/cut", "Rust", 12),
    ("uutils-0.2.2/dd", "Rust", 12),
    ("uutils-0.2.2/tail", "Rust", 11),
    ("uutils-0.2.2/comm", "Rust", 12),
    ("uutils-0.2.2/sort", "Rust", None),
    ("uutils-0.2.2/rm", "Rust", 12),
    ("uutils-0.2.2/cp", "Rust", 13),
    ("uutils-0.2.2/mv", "Rust", 14),
    ("uutils-0.2.2/mkdir", "Rust", 12),
    ("uutils-0.2.2/install", "Rust", 12),
    ("uutils-0.2.2/touch", "Rust", 12),
    ("uutils-0.2.2/mknod", "Rust", 12),
    ("uutils-0.2.2/printenv", "Rust", 11),
    ("uutils-0.2.2/nohup", "Rust", 11),
    ("uutils-0.2.2/chroot", "Rust", 11),
    ("uutils-0.2.2/kill", "Rust", 12),
    ("uutils-0.2.2/id", "Rust", 12),
    ("uutils-0.2.2/ln", "Rust", 12),
    ("uutils-0.2.2/split", "Rust", 12),
    ("uutils-0.2.2/chcon", "Rust", None),
    ("uutils-0.2.2/env", "Rust", 17),
    ("uutils-0.2.2/expr", "Rust", 10),
    ("uutils-0.2.2/tr", "Rust", 12),
]


def write_census():
    p = OUT / "cve_census.csv"
    with p.open("w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["cve", "language", "utility", "function", "semantic_depth", "status", "notes"])
        for cve, lang, util, fn, depth, status, notes in ROWS:
            w.writerow([cve, lang, util, fn, "" if depth is None else depth, status, notes])
    return p


def write_maxdepth():
    p = OUT / "callgraph_max_depth.csv"
    with p.open("w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["executable", "language", "max_semantic_depth"])
        for exe, lang, d in MAXDEPTH:
            w.writerow([exe, lang, "" if d is None else d])
    return p


def stats():
    def summarize(lang):
        depths = [d for (_, l, _, _, d, s, _) in ROWS if l == lang and s == "observed"]
        hist = Counter(depths)
        n = len(depths)
        mean = sum(depths) / n if n else float("nan")
        cves = {r[0] for r in ROWS if r[1] == lang}
        excluded = sum(1 for r in ROWS if r[1] == lang and r[5] == "excluded")
        maxd = [d for (_, l, d) in MAXDEPTH if l == lang and d is not None]
        return hist, n, mean, len(cves), excluded, (sum(maxd) / len(maxd) if maxd else float("nan"))

    lines = []
    for lang in ("C", "Rust"):
        hist, n, mean, ncve, exc, meanmax = summarize(lang)
        lines.append(f"== {lang} ==")
        lines.append(f"  distinct CVEs: {ncve}   observed vuln-functions: {n}   excluded (N/A): {exc}")
        lines.append(f"  mean vuln-function depth: {mean:.2f}")
        lines.append(f"  mean executable max depth: {meanmax:.2f}")
        lo, hi = (min(hist), max(hist)) if hist else (0, 0)
        for d in range(lo, hi + 1):
            c = hist.get(d, 0)
            lines.append(f"    depth {d:>2}: {c:>2} {'#' * c}")
    return "\n".join(lines)


if __name__ == "__main__":
    print("wrote", write_census())
    print("wrote", write_maxdepth())
    print()
    print(stats())
