#!/bin/bash
# Install or roll back device initialization options and RT shader compile settings.
set -euo pipefail
cd "$(dirname "$0")"
exec python3 tools/metal_rt_boot.py "$@"
