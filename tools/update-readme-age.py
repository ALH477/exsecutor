#!/usr/bin/env python3
# tools/update-readme-age.py
# SPDX-FileCopyrightText: 2026 DeMoD LLC
# SPDX-License-Identifier: GPL-3.0-or-later
"""Rewrite the project-age line in README.md.

The line sits between the markers

    <!-- exsecutor:age:start -->  ...  <!-- exsecutor:age:end -->

and states the calendar age of the repository, counted in UTC from the day
GitHub records as its creation, 2026-09-11. Only the text between the markers
changes; everything else in README.md is left byte for byte as it was.

    tools/update-readme-age.py                 # today, in UTC
    tools/update-readme-age.py --today 2026-12-28
    tools/update-readme-age.py --check         # exit 1 if the line is stale

Exit status: 0 when README.md is current (or was updated), 1 with --check when
it is stale, 2 when the markers are missing, duplicated or malformed.
"""

import argparse
import calendar
import datetime as dt
import sys
from pathlib import Path

CREATED = dt.date(2026, 9, 11)
START = "<!-- exsecutor:age:start -->"
END = "<!-- exsecutor:age:end -->"
README = Path(__file__).resolve().parent.parent / "README.md"


def add_months(d: dt.date, n: int) -> dt.date:
    """d shifted forward by n calendar months, clamped to the month's end."""
    m0 = d.month - 1 + n
    year, month = d.year + m0 // 12, m0 % 12 + 1
    return dt.date(year, month, min(d.day, calendar.monthrange(year, month)[1]))


def age_text(today: dt.date) -> str:
    if today < CREATED:
        raise ValueError(f"{today} is before the creation date {CREATED}")
    months = (today.year - CREATED.year) * 12 + today.month - CREATED.month
    if add_months(CREATED, months) > today:
        months -= 1
    days = (today - add_months(CREATED, months)).days
    total = (today - CREATED).days
    plural = lambda n, word: f"{n} {word}" if n == 1 else f"{n} {word}s"
    return (
        f"Project age: {plural(months, 'month')}, {plural(days, 'day')} "
        f"({plural(total, 'day')}, created {CREATED.isoformat()} UTC)"
    )


def rewrite(text: str, new: str) -> str:
    if text.count(START) != 1 or text.count(END) != 1:
        raise LookupError(
            f"README.md must contain exactly one {START} and one {END}"
        )
    a = text.index(START) + len(START)
    b = text.index(END)
    if b < a or "\n" in text[a:b]:
        raise LookupError("the age markers must be in order on one line")
    return text[:a] + new + text[b:]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--today", help="UTC date to compute for (YYYY-MM-DD)")
    ap.add_argument("--check", action="store_true", help="do not write; fail if stale")
    ap.add_argument("--readme", type=Path, default=README)
    args = ap.parse_args()

    today = (
        dt.date.fromisoformat(args.today)
        if args.today
        else dt.datetime.now(dt.timezone.utc).date()
    )
    raw = args.readme.read_bytes().decode("utf-8")
    try:
        updated = rewrite(raw, age_text(today))
    except (LookupError, ValueError) as e:
        print(f"update-readme-age: {e}", file=sys.stderr)
        return 2
    if updated == raw:
        print(f"update-readme-age: current: {age_text(today)}")
        return 0
    if args.check:
        print(f"update-readme-age: stale; expected: {age_text(today)}", file=sys.stderr)
        return 1
    args.readme.write_bytes(updated.encode("utf-8"))
    print(f"update-readme-age: updated: {age_text(today)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
