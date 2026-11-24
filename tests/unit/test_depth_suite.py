"""Suite contract runner and feedback summary formatting."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

from src.suite import SuiteRunner, SummaryFormatter


def make_suite(tmp_path: Path, body: str) -> Path:
    suite = tmp_path / "suite"
    suite.mkdir()
    run = suite / "run"
    run.write_text("#!/bin/sh\n" + body)
    run.chmod(0o755)
    return suite


# ---------------------------------------------------------------- SuiteRunner
def test_missing_run_script(tmp_path):
    res = SuiteRunner().run(tmp_path, tmp_path, tmp_path / "r.json")
    assert res["ok"] is False and "no executable `run`" in res["error"] and res["cases"] == []


def test_passing_suite_with_report(tmp_path):
    report = {"passed": 2, "failed": 0, "cases": [{"name": "a", "status": "pass"}, {"name": "b", "status": "pass"}]}
    suite = make_suite(tmp_path, f"""
test "$2" = "--report" || exit 9
test -d "$1" || exit 8
test "$(pwd)" = "{tmp_path / 'suite'}" || exit 7
echo out-line
echo err-line >&2
cat > "$3" <<'EOF'
{json.dumps(report)}
EOF
exit 0
""")
    project = tmp_path / "proj"
    project.mkdir()
    res = SuiteRunner().run(suite, project, tmp_path / "report.json")
    assert res["ok"] and res["exit_code"] == 0 and not res["timed_out"]
    assert (res["passed"], res["failed"]) == (2, 0) and len(res["cases"]) == 2
    assert res["stdout_tail"].strip() == "out-line" and res["stderr_tail"].strip() == "err-line"


def test_counts_derived_from_cases_and_nonzero_exit(tmp_path):
    cases = [{"name": "a", "status": "pass"}, {"name": "b", "status": "fail"}, {"name": "c", "status": "timeout"}]
    suite = make_suite(tmp_path, f"""cat > "$3" <<'EOF'
{json.dumps({"cases": cases})}
EOF
exit 1
""")
    res = SuiteRunner().run(suite, tmp_path, tmp_path / "report.json")
    assert res["ok"] is False and res["exit_code"] == 1 and (res["passed"], res["failed"]) == (1, 2)


def test_exit_zero_is_ok_even_if_report_counts_failures(tmp_path):
    # the contract: exit status decides
    suite = make_suite(tmp_path, 'echo \'{"passed": 0, "failed": 1, "cases": []}\' > "$3"\nexit 0\n')
    res = SuiteRunner().run(suite, tmp_path, tmp_path / "r.json")
    assert res["ok"] is True and res["failed"] == 1


@pytest.mark.parametrize("content", ["not json", None])
def test_bad_or_missing_report(tmp_path, content):
    body = "echo crashed >&2\nexit 3\n" if content is None else f"echo '{content}' > \"$3\"\nexit 3\n"
    suite = make_suite(tmp_path, body)
    res = SuiteRunner().run(suite, tmp_path, tmp_path / "r.json")
    assert res["ok"] is False and res["exit_code"] == 3 and res["cases"] == []
    if content is None:
        assert "crashed" in res["stderr_tail"]


def test_report_that_is_a_json_list_is_tolerated(tmp_path):
    suite = make_suite(tmp_path, "echo '[]' > \"$3\"\nexit 1\n")
    res = SuiteRunner().run(suite, tmp_path, tmp_path / "r.json")
    assert res["ok"] is False and res["passed"] == 0


def test_timeout(tmp_path):
    suite = make_suite(tmp_path, "echo started\nexec sleep 5\n")
    res = SuiteRunner(timeout_s=0.3).run(suite, tmp_path, tmp_path / "r.json")
    assert res["timed_out"] and res["exit_code"] == 124 and res["ok"] is False
    assert res["elapsed_s"] < 4


def test_output_tails_are_capped(tmp_path):
    suite = make_suite(tmp_path, "head -c 10000 /dev/zero | tr '\\0' 'x'\nexit 0\n")
    res = SuiteRunner().run(suite, tmp_path, tmp_path / "r.json")
    assert len(res["stdout_tail"]) == 4000


# ---------------------------------------------------------------- SummaryFormatter
def test_from_config_and_defaults():
    f = SummaryFormatter.from_config({"max_failures": 1, "max_detail_chars": 2})
    assert (f.max_failures, f.max_detail_chars) == (1, 2)
    d = SummaryFormatter.from_config({})
    assert (d.max_failures, d.max_detail_chars) == (25, 300)


def test_pass_summary_is_one_line():
    text = SummaryFormatter().format({"ok": True, "passed": 4, "failed": 0, "cases": [{"name": "a", "status": "pass"}]})
    assert text == "TESTS: PASS (4/4 passed)"


def test_timeout_and_error_lines():
    text = SummaryFormatter().format({"ok": False, "timed_out": True, "error": "suite has no executable `run`", "cases": []})
    lines = text.splitlines()
    assert lines[0] == "TESTS: FAIL (0/0 passed)"
    assert "The test suite timed out." in lines and "suite has no executable `run`" in lines


def test_detail_truncation_boundary():
    f = SummaryFormatter(max_detail_chars=5)
    exact = f.format({"ok": False, "passed": 0, "failed": 1, "cases": [{"name": "n", "status": "fail", "detail": "12345"}]})
    assert exact.endswith("FAIL n: 12345")
    over = f.format({"ok": False, "passed": 0, "failed": 1, "cases": [{"name": "n", "status": "fail", "detail": "123456"}]})
    assert over.endswith("FAIL n: 12345...")


def test_failure_cap_and_defaults_for_missing_fields():
    cases = [{"status": "crash"}] + [{"name": f"c{i}", "status": "fail", "detail": i} for i in range(4)]
    text = SummaryFormatter(max_failures=3).format({"ok": False, "passed": 0, "failed": 5, "cases": cases})
    assert "  - CRASH ?: " in text and "FAIL c1: 1" in text and "c2" not in text
    assert text.splitlines()[-1] == "  ... 2 more failing cases omitted"
    no_status = SummaryFormatter().format({"ok": False, "cases": [{"name": "x"}]})
    assert "  - FAIL x: " in no_status


def test_output_tail_only_without_failing_cases_and_capped():
    tail = "o" * 1000 + "e" * 1000
    text = SummaryFormatter().format({"ok": False, "cases": [], "stdout_tail": "o" * 1000, "stderr_tail": "e" * 1000})
    assert text.endswith(tail[-1500:]) and "Suite output (tail):" in text
    assert len(text.split("Suite output (tail):\n")[1]) == 1500
    with_cases = SummaryFormatter().format({"ok": False, "cases": [{"name": "a", "status": "fail"}], "stdout_tail": "zzz"})
    assert "zzz" not in with_cases
    passing = SummaryFormatter().format({"ok": True, "cases": [], "stdout_tail": "zzz"})
    assert "zzz" not in passing
    blank = SummaryFormatter().format({"ok": False, "cases": [], "stdout_tail": "  \n"})
    assert "Suite output" not in blank
