"""Build the unified B branch with the fixed A/C phase4 providers."""
import os
from pathlib import Path
import subprocess
import b49_build as build

build.A = "663e14d08fb90a5fa0d6922ddd0ae687de03b81d"
build.C = "89c56483d1db38b0357ae68229cceaaa51e1287e"

if __name__ == "__main__":
    repo = Path(__file__).resolve().parents[1]
    os.environ["B_MM_REPO"] = str(repo)
    changed = subprocess.check_output(
        ["git", "diff", "--name-only", "559d64eb545607a619cd34ece36c2b31b3f4dd91", "--",
         "Makefile", "kernel", "include", "tests", "tools", "user"], cwd=repo, text=True).splitlines()
    build.B_CHANGED = sorted(set(build.B_CHANGED + [
        n for n in changed if (repo/n).is_file()
    ]))
    build.main()
