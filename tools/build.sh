#!/usr/bin/env bash
# Compila, grava e monitora o firmware no Linux.
set -euo pipefail

usage() {
    cat <<'USAGE'
Uso: tools/build.sh [build|upload|monitor] [porta]

  build    só compila (padrão)
  upload   compila e grava no ESP32
  monitor  mostra o log serial

Sem a porta (ex.: /dev/ttyUSB0), o PlatformIO tenta detectá-la.
USAGE
}

action=${1:-build}
port=${2:-}
case $action in
    build | upload | monitor) ;;
    -h | --help) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
esac

firmware_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../firmware" && pwd)

pio=$(command -v pio || true)
[[ -n $pio ]] || pio=$HOME/.platformio/penv/bin/pio
[[ -x $pio ]] || { echo 'PlatformIO não encontrado (veja firmware/README.md).' >&2; exit 1; }

if [[ $action == monitor ]]; then
    exec "$pio" device monitor -d "$firmware_dir" ${port:+--port "$port"}
fi

[[ -f $firmware_dir/src/config.h ]] ||
    { echo 'Falta firmware/src/config.h: copie o config.example.h e defina a senha.' >&2; exit 1; }
for file in ca.crt server.crt server.key; do
    [[ -f $firmware_dir/certs/$file ]] ||
        { echo "Falta firmware/certs/$file: rode tools/gen-certs.sh." >&2; exit 1; }
done

if [[ $action == upload ]]; then
    exec "$pio" run -d "$firmware_dir" -t upload ${port:+--upload-port "$port"}
fi
exec "$pio" run -d "$firmware_dir"
