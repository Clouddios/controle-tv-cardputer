#!/bin/bash
# Copia a pasta sd/ do projeto para o cartao do Cardputer (sem apagar o que ja existe la).
# Uso: tools/copia_sd.sh ["/Volumes/M5STACK ADV"]
set -e
DESTINO="${1:-/Volumes/M5STACK ADV}"
ORIGEM="$(cd "$(dirname "$0")/.." && pwd)/sd/"
[ -d "$DESTINO" ] || { echo "Cartao nao encontrado em $DESTINO"; exit 1; }
rsync -rt --exclude ".DS_Store" --exclude "._*" "$ORIGEM" "$DESTINO/"
dot_clean -m "$DESTINO" 2>/dev/null || true
find "$DESTINO" -name "._*" -delete 2>/dev/null || true
sync
echo "Copiado para $DESTINO"
