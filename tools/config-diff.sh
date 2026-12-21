#!/bin/bash
# List options enabled (=y) in the port kernel config that are not enabled in the stock one.
# Those are the candidates to drop when the port kernel is too big.
#
# Usage: tools/config-diff.sh STOCK_CONFIG PORT_CONFIG
#   stock config: tools/extract-ikconfig stock_boot/kernel > stock.config
#   port config:  out/kernel.config (artifact of the CI build)
set -euo pipefail

STOCK=${1:?usage: $0 STOCK_CONFIG PORT_CONFIG}
PORT=${2:?usage: $0 STOCK_CONFIG PORT_CONFIG}

enabled() { grep -E '^CONFIG_[A-Za-z0-9_]+=y$' "$1" | sed 's/=y$//' | sort -u; }

echo "enabled in stock: $(enabled "$STOCK" | wc -l)"
echo "enabled in port:  $(enabled "$PORT" | wc -l)"
echo
echo "== enabled only in the port config =="
comm -13 <(enabled "$STOCK") <(enabled "$PORT")
