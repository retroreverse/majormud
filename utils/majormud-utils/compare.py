#!/usr/bin/env python3
"""Compare the files in out/ with the references in ref/, without building."""
import sys
from build import compare
sys.exit(compare('--skip-icomp' in sys.argv))
