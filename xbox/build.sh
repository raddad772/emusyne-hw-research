#!/bin/sh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
# build.sh [make EXTRA flags...]: builds bin/default.xbe and xbox-hw-probe.iso with nxdk.
# Needs NXDK_DIR (an nxdk checkout, built) and nxdk's bin/ plus clang/lld on PATH, e.g.
#   export NXDK_DIR=$HOME/nxdk PATH=$NXDK_DIR/bin:$PATH
set -e
cd "$(dirname "$0")"
[ -n "$NXDK_DIR" ] || { echo "set NXDK_DIR to an nxdk checkout" >&2; exit 1; }
rm -f main.obj main.exe bin/default.xbe xbox-hw-probe.iso
make EXTRA="$*"
ls -l bin/default.xbe xbox-hw-probe.iso
