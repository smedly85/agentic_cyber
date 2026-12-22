#!/usr/bin/env python3
"""Runtime property checks for nas cases: none. Every nas case has a frozen golden
answer, so runner.py compares bytes and never calls a check; CHECKS stays empty so
the stage bundle's props pruning finds the mapping it expects."""
from __future__ import annotations

CHECKS: dict = {}
