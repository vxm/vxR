#!/bin/sh
# Isolated process using only the installed Python packages and local weights.
set -eu
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
BASE=/Applications/oMLX.app/Contents/Resources/Python
export PYTHONHOME="$BASE/cpython-3.11"
export PYTHONPATH="$BASE/framework-mlx-base/lib/python3.11/site-packages"
export PYTHONNOUSERSITE=1 HF_HUB_OFFLINE=1 TOKENIZERS_PARALLELISM=false
export VECLIB_MAXIMUM_THREADS=1 OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
if [ "${1:-}" = "--test-decoder" ]; then
    exec nice -n 15 "$PYTHONHOME/bin/python3" -B "$HERE/test_cpu_choice.py"
fi
exec nice -n 15 "$PYTHONHOME/bin/python3" -B "$HERE/run.py" \
    --rocket-next "${ROCKET_NEXT_ROOT:-$HERE/../../../rocket-next}" "$@"
