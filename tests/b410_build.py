"""Reproduce the C9/B phase4 combination in an isolated source tree."""
import sys
from pathlib import Path
import b49_build as build

build.A = "663e14d08fb90a5fa0d6922ddd0ae687de03b81d"
build.C = "89c56483d1db38b0357ae68229cceaaa51e1287e"

if __name__ == "__main__":
    build.main()
