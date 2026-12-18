#!/usr/bin/env bash
set -euo pipefail

tag="${1:-${GITHUB_REF_NAME:-}}"

python3 - "$tag" <<'PY'
import re
import sys
from pathlib import Path

tag = sys.argv[1]
if not re.fullmatch(r"v(?:0|[1-9]\d*)\.(?:0|[1-9]\d*)\.(?:0|[1-9]\d*)", tag):
    sys.exit(f"Invalid release tag: {tag!r}. Expected vMAJOR.MINOR.PATCH.")

cmake = Path("CMakeLists.txt").read_text(encoding="utf-8")
project = re.search(r"(?is)\bproject\s*\(\s*EquipmentMonitor\b([^)]*)\)", cmake)
if not project:
    sys.exit("EquipmentMonitor project declaration not found in CMakeLists.txt.")
version = re.search(r"(?i)\bVERSION\s+([0-9]+(?:\.[0-9]+){1,3})(?=\s|$)", project.group(1))
if not version or f"v{version.group(1)}" != tag:
    actual = version.group(1) if version else "missing"
    sys.exit(f"CMake version {actual} does not match release tag {tag}.")
print(f"Verified release version: {tag}")
PY
