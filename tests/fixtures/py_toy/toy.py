"""Toy program for the depth-mode tests (the Python twin of tests/fixtures/c_toy).

    toy [-s|-n] NUM...    sum the numbers, then square (-s) or negate (-n) the sum
"""
import sys

from util import apply, negate, parse_number, square


class Accumulator:
    def __init__(self):
        self.total = 0

    def add_all(self, items):
        for item in items:
            value = parse_number(item)
            if value is None:
                return False
            self.add(value)
        return True

    def add(self, value):
        self.total += value


def sum_all(items):
    acc = Accumulator()
    if not acc.add_all(items):
        return None
    return acc.total


def unused_debug():
    print("never called")


def main(argv):
    if len(argv) < 2:
        print("usage: toy [-s|-n] NUM...", file=sys.stderr)
        return 2
    op = None
    first = 1
    if argv[1] == "-s":
        op, first = square, 2
    elif argv[1] == "-n":
        op, first = negate, 2
    total = sum_all(argv[first:])
    if total is None:
        print("toy: invalid number", file=sys.stderr)
        return 1
    if op is not None:
        total = apply(op, total)
    print(total)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
