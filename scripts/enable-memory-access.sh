#!/bin/bash
# Give kook-helper the one capability it needs to read a running game's memory.
#
# Kook's window stays unprivileged; only this small helper gets CAP_SYS_PTRACE,
# and it only opens processes owned by the user who started it. The capability
# lives on the file, so run this again after rebuilding or reinstalling the
# helper.
#
# Usage: scripts/enable-memory-access.sh [path to kook-helper]
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
helper="${1:-}"
if [[ -z "$helper" ]]; then
    if command -v kook-helper >/dev/null 2>&1; then
        helper="$(command -v kook-helper)"
    elif [[ -x "$root/build/kook-helper" ]]; then
        helper="$root/build/kook-helper"
    else
        printf 'kook-helper was not found. Build or install Kook first, or pass its path.\n' >&2
        exit 1
    fi
fi
if [[ ! -x "$helper" ]]; then
    printf '%s is not an executable.\n' "$helper" >&2
    exit 1
fi
if ! command -v setcap >/dev/null 2>&1; then
    printf 'setcap is missing. Install libcap.\n' >&2
    exit 1
fi

printf 'Giving %s CAP_SYS_PTRACE...\n' "$helper"
sudo setcap cap_sys_ptrace=ep "$helper"
if command -v getcap >/dev/null 2>&1; then
    getcap "$helper"
fi
printf 'Done. Restart Kook, or press "Check again" in its access dialog.\n'
