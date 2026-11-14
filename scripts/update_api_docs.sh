#!/usr/bin/env bash
# Rewrites docs/api-schema.json and docs/API.md from what the daemon declares. Run after changing a method's
# parameters, then commit both files. The unit test that compares them is the one that writes them.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake --build --preset debug --target unit_api
HUYSYNC_UPDATE_API_DOCS=1 env -u LD_LIBRARY_PATH build/debug/tests/unit/unit_api "[schema]"
git status --short docs/api-schema.json docs/API.md
