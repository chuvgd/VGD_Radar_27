#!/usr/bin/env bash
# DDSDR 发射端启动脚本。
# 优先使用当前 python3；如果它没有 pyadi-iio，则自动尝试常见的 radar/sdr conda 环境。
# 也可以显式指定：PYTHON_BIN=/path/to/python ./tx.sh --mode info
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PYTHON_BIN="${PYTHON_BIN:-python3}"

if ! "$PYTHON_BIN" -c 'import adi' >/dev/null 2>&1; then
  for candidate in \
    "$HOME/miniconda3/envs/radar/bin/python" \
    "$HOME/miniconda3/envs/sdr/bin/python" \
    "$HOME/miniconda3/bin/python"
  do
    if [ -x "$candidate" ] && "$candidate" -c 'import adi' >/dev/null 2>&1; then
      PYTHON_BIN="$candidate"
      break
    fi
  done
fi

exec "$PYTHON_BIN" "$SCRIPT_DIR/tx_app.py" "$@"
