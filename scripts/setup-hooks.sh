#!/bin/bash
# Point git at the repository's hooks (scripts/hooks/).
set -e
cd "$(dirname "$0")/.."
git config core.hooksPath scripts/hooks
chmod +x scripts/hooks/* scripts/*.sh
echo "hooks installed: $(git config core.hooksPath)"
