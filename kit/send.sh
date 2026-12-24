#!/usr/bin/env bash
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
CTR_KIT="$ROOT/deps/starboard-ctr/kit"

if [ ! -f "$CTR_KIT/send.sh" ]; then
  echo "error: deps/starboard-ctr is not initialised; run:" >&2
  echo "  git submodule update --init --recursive" >&2
  exit 2
fi

export STARBOARD_TITLE_NAME="New Super Mario Bros. 2"
export STARBOARD_TITLE_SLUG="nsmb2"
export STARBOARD_SD_DIR="switch/nsmb2"
export STARBOARD_NRO_NAME="nsmb2.nro"
exec bash "$CTR_KIT/send.sh" "$@"
