#!/bin/bash
# Starts the DE10-Lite as a UCI engine for programs in WSL.
cd "$(dirname "$0")/.." || exit 1
exec "$(tr -d '\r' < build/python_path.txt)" -m host.uci --chess "${IMAGE:-64}" "$@"
