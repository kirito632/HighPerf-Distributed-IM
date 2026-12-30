#!/usr/bin/env python3
"""Compatibility entry point for authenticated long-connection load."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent / "load"))
from load_im import main

sys.argv.insert(1, "connections")
main()
