"""Run from WSL/Linux with Docker. No LLM. Each run uses a temporary lineage."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from project_tree import digest, files
import project_target


class Project(unittest.TestCase):
    def test_tree_identity(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            a, b = root / "a.c", root / "b.c"
            a.write_text("x")
            b.write_text("y")
            first = digest(root)
            a.unlink()
            a.write_text("x")
            self.assertEqual(first, digest(root))
            a.rename(root / "c.c")
            self.assertNotEqual(first, digest(root))
            a.symlink_to(b)
            with self.assertRaises(ValueError):
                files(root)

    def test_pending_target_and_dispatch(self):
        plan = project_target.for_lineage(ROOT, "c-5gc")
        self.assertEqual(9, len(plan["checkpoints"]))
        for args in [["preflight", "c-5gc"], ["check", "c-project-fixture", "000", "cc"]]:
            result = subprocess.run([sys.executable, ROOT / project_target.DRIVER, *args],
                                    capture_output=True)
            self.assertEqual(2, result.returncode)
        missing = subprocess.run([sys.executable, ROOT / project_target.DRIVER, "preflight", "c-project-fixture"],
                                 env=dict(os.environ, PATH=""), capture_output=True)
        self.assertEqual(2, missing.returncode)
        self.assertIn(b"docker", missing.stderr)
        with tempfile.TemporaryDirectory() as tmp:
            marker = Path(tmp, "native")
            direct = subprocess.run(["bash", "scripts/run_experiment.sh", "--model", "ollama_chat/fixture",
                                     "--prompt", plan["checkpoints"][0]["prompt"], "--source", "src/c_5gc/main.c",
                                     "--source-mode", "new", "--temperature", "1", "--build-cmd", f"touch {marker}",
                                     "--output-dir", tmp], cwd=ROOT, capture_output=True)
            self.assertNotEqual(direct.returncode, 0)
            self.assertIn(b"registered Docker project", direct.stderr)
            self.assertFalse(marker.exists())

    def test_public_context_is_checkpoint_scoped(self):
        data = project_target.read(ROOT, "c-project-fixture")
        with tempfile.TemporaryDirectory() as tmp:
            bundle = Path(tmp, "public")
            project_target.public_bundle(ROOT, data, "000", bundle)
            self.assertEqual(["base.md"], [p.name for p in bundle.iterdir()])
            (bundle / "double.md").write_text("future")
            result = subprocess.run([sys.executable, ROOT / project_target.DRIVER, "context",
                                     data["target"], "000", "new", data["checkpoints"][0]["prompt"],
                                     bundle, data["test_dir"]], cwd=ROOT, capture_output=True)
            self.assertEqual(2, result.returncode)

    def test_lineage(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp, "run")
            editor = Path(tmp, "editor")
            shutil.copyfile(Path(__file__).parent / "project_fixture/editor.py", editor)
            editor.chmod(0o755)
            args = ["bash", "scripts/run_lineage_experiment.sh", "--project", "c-project-fixture",
                    "--model", "ollama_chat/fixture", "--lineages", "1", "--temperature", "1",
                    "--max-loops", "1", "--lineage-seed-base", "17", "--output-dir", str(out)]
            env = dict(os.environ, AIDER_BIN=str(editor), PYTHONDONTWRITEBYTECODE="1")
            def run():
                return subprocess.run(args, env=env, cwd=ROOT, capture_output=True, text=True)
            first = run()
            lineage = out / "lineage-001"
            record_path = lineage / "lineage.json"
            self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
            self.assertTrue((lineage / "final/src/c_project_fixture").is_dir(), first.stdout + first.stderr)
            record = json.loads(record_path.read_text())
            a, b = record["stages"]
            self.assertEqual((a["repair_loops"], b["repair_loops"]), (1, 0))
            self.assertEqual(a["candidate_sha256"], b["seed_sha256"])
            self.assertEqual(a["sampling_seed"], 17)
            self.assertTrue(a["overall_success"] and b["overall_success"])
            tree = lineage / record["final_source"]
            self.assertEqual(files(tree), ["config/value.h", "left/value.c", "main.c", "right/value.c", "values.h"])
            self.assertEqual(digest(tree), b["candidate_sha256"])
            second = run()
            self.assertEqual(second.returncode, 0, second.stdout + second.stderr)
            self.assertTrue(all(s["reused_existing_stage_run"] for s in json.loads(record_path.read_text())["stages"]))
            (Path(a["candidate"]) / "values.h").write_text("drift")
            third = run()
            self.assertNotEqual(third.returncode, 0)
            self.assertIn("differs from the validated tree", third.stderr)


if __name__ == "__main__":
    unittest.main()
