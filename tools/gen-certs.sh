#!/usr/bin/env bash
# Gera a CA local e o certificado do ESP32 (equivalente Linux do gen-certs.ps1).
# A CA é criada uma única vez; rodar de novo renova só o certificado do servidor.
set -euo pipefail

tools_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ca_dir=$tools_dir/ca
out_dir=$(dirname -- "$tools_dir")/firmware/certs

command -v openssl >/dev/null || { echo 'openssl não encontrado.' >&2; exit 1; }

mkdir -p "$ca_dir" "$out_dir"
ca_key=$ca_dir/ca.key
ca_crt=$ca_dir/ca.crt

if [[ ! -f $ca_key ]]; then
    # nameConstraints: mesmo confiada no celular, a CA só vale para o ESP32.
    (umask 077; openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -sha256 \
        -days 3650 -subj '/CN=mi-wifi-bridge CA' -keyout "$ca_key" -out "$ca_crt" \
        -addext 'basicConstraints=critical,CA:TRUE,pathlen:0' \
        -addext 'keyUsage=critical,keyCertSign,cRLSign' \
        -addext 'nameConstraints=critical,permitted;IP:192.168.4.1/255.255.255.255,permitted;DNS:mi-wifi-bridge.invalid')
fi

csr=$ca_dir/server.csr
ext=$ca_dir/server.ext
cat > "$ext" <<'EXT'
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=serverAuth
subjectAltName=IP:192.168.4.1
authorityKeyIdentifier=keyid
EXT

(umask 077; openssl req -new -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -sha256 \
    -subj '/CN=mi-wifi-bridge ESP32' -keyout "$out_dir/server.key" -out "$csr")
openssl x509 -req -sha256 -days 825 -in "$csr" -CA "$ca_crt" -CAkey "$ca_key" \
    -set_serial "0x$(openssl rand -hex 16)" -extfile "$ext" -out "$out_dir/server.crt"

cp "$ca_crt" "$out_dir/ca.crt"
rm "$csr" "$ext"

openssl verify -CAfile "$ca_crt" "$out_dir/server.crt"
echo "Certificados em $out_dir. Guarde $ca_key e não a compartilhe."
