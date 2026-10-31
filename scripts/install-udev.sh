#!/bin/sh
# Explicitly privileged, separate from the per-user installation. Never runs sudo.
set -eu
exec python3 "$(dirname "$0")/install_manager.py" udev-install "$@"
