#!/usr/bin/env bash
# Build, test and create the SBOM on Linux. Output goes to ~/.cache by default,
# because building on a Windows drive from WSL is slow.
set -euo pipefail
src="$(cd "$(dirname "$0")" && pwd)"
out="${1:-$HOME/.cache/lemonade-manager/build}"
cmake -S "$src" -B "$out"
cmake --build "$out" --parallel
ctest --test-dir "$out" --output-on-failure
echo "Run: $out/lemonade_manager"
echo "SBOM: $out/sbom.cdx.json"
