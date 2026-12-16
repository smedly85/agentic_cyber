"""Trusted project manifests, public context and Docker adapter dispatch."""

import argparse
import hashlib
import json
from pathlib import Path
import sys

from project_tree import relative_name


ROOT = Path(__file__).resolve().parents[1]
PROJECTS = {
    "c-5gc": "experiments/5g-core/c-5gc.proposed.json",
    "c-project-fixture": "scripts/validation/project_fixture/manifest.json",
}
DRIVER = "scripts/project_target.py"


def source_root(target):
    return "src/" + target.replace("-", "_")


def read(repo, target):
    data = json.loads((repo / PROJECTS[target]).read_text())
    if (data["target"] != target or data["design_version"] != 1
            or data["execution_backend"] != "docker"
            or data["source_root"] != source_root(target)
            or data["editable_suffixes"] != [".c", ".h"]):
        raise ValueError(f"invalid Docker project declaration for {target}")
    for path in data["initial_edit_paths"]:
        if Path(relative_name(path)).suffix not in data["editable_suffixes"]:
            raise ValueError(f"invalid initial editable file: {path}")
    if not data["initial_edit_paths"]:
        raise ValueError("project requires an initial editable path")
    previous = None
    procedures = set()
    for index, cp in enumerate(data["checkpoints"]):
        if cp["id"] != f"{index:03}" or cp["predecessor"] != previous:
            raise ValueError("invalid checkpoint ancestry")
        current = cp["implemented_procedures"]
        if not isinstance(current, list) or not procedures < set(current) or len(set(current)) != len(current):
            raise ValueError("project procedures must be unique and cumulative")
        procedures = set(current)
        relative_name(cp["prompt"])
        previous = cp["id"]
    return data


def command(target, action, checkpoint=None):
    parts = ['python3 "$HELDOUT_ROOT/scripts/project_target.py"', action, target]
    if checkpoint is not None:
        parts.append(checkpoint)
    return " ".join(parts)


def public_inputs(repo, data, checkpoint):
    # Positive allowlist under a dedicated public subtree. Never stage the suite
    # directory or traverse private material to derive the public population.
    base = repo / relative_name(data["test_dir"]) / "public"
    entries = {}
    for cp in data["checkpoints"]:
        for name in cp.get("public_files", []):
            path = base / relative_name(name)
            if path.resolve() != path.absolute() or not path.is_file():
                raise ValueError(f"invalid public project input: {name}")
            entries[name] = path.read_bytes()
        if cp["id"] == checkpoint:
            break
    else:
        raise ValueError(f"unknown project checkpoint: {checkpoint}")
    return entries


def public_bundle(repo, data, checkpoint, output=None):
    entries = public_inputs(repo, data, checkpoint)
    if output is not None:
        if not entries:
            raise ValueError("public checkpoint bundle has not been provisioned")
        output.mkdir(parents=True, exist_ok=False)
        for name, contents in entries.items():
            dest = output / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(contents)
    hashes = {n: hashlib.sha256(v).hexdigest() for n, v in sorted(entries.items())}
    return hashlib.sha256(json.dumps(hashes, sort_keys=True).encode()).hexdigest()


def for_lineage(repo, target):
    data = read(repo, target)
    # Adapt to the lineage runner's existing plan/metadata vocabulary. Include
    # the full original manifest in the fingerprint, including procedure IDs.
    return dict(schema_version=1, utility=target, program=data["program"],
                source_path=data["source_root"], executable_path=data["executable_path"],
                test_dir=data["test_dir"], judge=DRIVER, build_command=command(target, "build"),
                extra_test_command=command(target, "heldout"), project=data,
                checkpoints=[dict(cp, feature_test_command=command(target, "public", cp["id"]))
                             for cp in data["checkpoints"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["bundle", "preflight", "build", "public", "heldout",
                                           "boundary", "check", "context", "edit-paths", "source-owner"])
    parser.add_argument("target", help="registered project (worktree path for source-owner)")
    parser.add_argument("checkpoint", nargs="?")
    parser.add_argument("args", nargs="*")
    args = parser.parse_args()
    if args.action == "source-owner":
        for target in PROJECTS:
            root = source_root(target)
            if args.target == root or args.target.startswith(root + "/"):
                print(target)
                break
        return 0
    data = read(ROOT, args.target)
    if args.checkpoint and args.checkpoint not in [cp["id"] for cp in data["checkpoints"]]:
        raise ValueError("unknown project checkpoint")
    if args.action == "bundle":
        print(public_bundle(ROOT, data, args.checkpoint, Path(args.args[0])))
        return 0
    if args.action == "edit-paths":
        for name in data["initial_edit_paths"]:
            print(Path(data["source_root"], name))
        return 0
    if args.action == "check":
        expected = [data["source_root"], command(args.target, "build"),
                    command(args.target, "public", args.checkpoint), command(args.target, "heldout")]
        if args.args != expected or args.checkpoint is None:
            raise ValueError("project requires canonical Docker commands and source root")
        return 0
    if args.action == "context":
        mode, prompt, source, dest = args.args
        cp = next(cp for cp in data["checkpoints"] if cp["id"] == args.checkpoint)
        if mode != cp["source_mode"] or Path(prompt).resolve() != ROOT / cp["prompt"] or dest != data["test_dir"]:
            raise ValueError("project prompt, source mode or public destination mismatch")
        root = Path(source).absolute()
        entries = public_inputs(ROOT, data, args.checkpoint)
        seen = set()
        if root.resolve() != root or not entries:
            raise ValueError("invalid project public bundle")
        for path in root.rglob("*"):
            name = path.relative_to(root).as_posix()
            if path.is_symlink():
                raise ValueError("symlink in public context")
            if path.is_dir():
                continue
            if name not in entries or not path.is_file() or path.read_bytes() != entries[name]:
                raise ValueError("unexpected project public context")
            seen.add(name)
        if seen != entries.keys():
            raise ValueError("incomplete project public context")
        return 0
    if args.target == "c-project-fixture":
        from validation.project_fixture.docker_adapter import dispatch
        return dispatch(args.action, data, args.checkpoint)
    raise ValueError(f"{args.target}: checkpoint Docker adapter, dependency lock and public judge pending")


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, KeyError, OSError) as error:
        print(f"project configuration: {error}", file=sys.stderr)
        sys.exit(2)
