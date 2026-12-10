"""Number helpers for toy.py."""


def is_digit_char(ch: str) -> bool:
    return "0" <= ch <= "9"


def parse_number(text: str) -> int | None:
    sign, i = 1, 0
    if text.startswith("-"):
        sign, i = -1, 1
    if i == len(text):
        return None
    value = 0
    for ch in text[i:]:
        if not is_digit_char(ch):
            return None
        value = value * 10 + (ord(ch) - ord("0"))
    return sign * value


def apply(op, value):
    return op(value)


def square(value):
    return value * value


def negate(value):
    return -value
