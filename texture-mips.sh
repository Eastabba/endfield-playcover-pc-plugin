#!/bin/bash
# Forward the opt-in existing-mip configuration workflow to its Python implementation.
set -euo pipefail
cd "$(dirname "$0")"
exec python3 tools/texture_mips.py "$@"
