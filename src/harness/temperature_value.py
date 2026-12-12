#!/usr/bin/env python3
"""Canonical numeric temperatures and their experiment-directory slugs.

Both shell runners call this module.  Keeping the float materialization and
the path spelling here prevents a controller from looking in a directory that
the stage runner could never create.
"""

from __future__ import annotations

import argparse
import math
import sys


class TemperatureError(ValueError):
    """A command-line temperature is not a usable finite number."""


def canonicalize(raw: str | float) -> str:
    """Return the shortest stable spelling of the represented Python float.

    Integer-valued floats deliberately retain ``.0``.  Thus 0, 0.0 and 0.00
    all become 0.0, while values such as 0.125 and 1.2 retain their value.
    Negative zero is collapsed to zero because it is the same numeric
    experimental condition.
    """
    try:
        value = float(raw)
    except (TypeError, ValueError) as error:
        raise TemperatureError(f"temperature must be numeric: {raw!r}") from error
    if not math.isfinite(value):
        raise TemperatureError(f"temperature must be finite: {raw!r}")
    if value == 0.0:
        value = 0.0
    return repr(value)


def slug(raw: str | float) -> str:
    """Return the directory component corresponding to ``canonicalize``."""
    return canonicalize(raw).replace(".", "p").replace("+", "plus")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    subparsers = parser.add_subparsers(dest="command", required=True)

    for command in ("canonical", "slug"):
        subparser = subparsers.add_parser(command)
        subparser.add_argument("value")

    args = parser.parse_args(argv)
    try:
        if args.command == "canonical":
            print(canonicalize(args.value))
        else:
            print(slug(args.value))
    except TemperatureError as error:
        print(error, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
