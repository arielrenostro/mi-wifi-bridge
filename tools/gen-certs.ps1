# Gera a CA local e o certificado do ESP32.
# A CA é criada uma única vez; rodar de novo renova só o certificado do servidor.
$ErrorActionPreference = 'Stop'

$root   = Split-Path -Parent $PSScriptRoot
$caDir  = Join-Path $PSScriptRoot 'ca'
$outDir = Join-Path $root 'firmware\certs'

$openssl = (Get-Command openssl -ErrorAction SilentlyContinue).Source
if (-not $openssl) { $openssl = Join-Path $env:ProgramFiles 'Git\usr\bin\openssl.exe' }
if (-not (Test-Path $openssl)) { throw 'openssl não encontrado (ele vem com o Git para Windows).' }

function Invoke-OpenSsl {
    # O openssl escreve o progresso no stderr, o que não é um erro.
    $ErrorActionPreference = 'Continue'
    & $openssl @args
    if ($LASTEXITCODE -ne 0) { throw "openssl falhou: $($args -join ' ')" }
}

New-Item -ItemType Directory -Force $caDir, $outDir | Out-Null

$caKey = Join-Path $caDir 'ca.key'
$caCrt = Join-Path $caDir 'ca.crt'
if (-not (Test-Path $caKey)) {
    # nameConstraints: mesmo confiada no celular, a CA só vale para o ESP32.
    Invoke-OpenSsl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -sha256 `
        -days 3650 -subj '/CN=mi-wifi-bridge CA' -keyout $caKey -out $caCrt `
        -addext 'basicConstraints=critical,CA:TRUE,pathlen:0' `
        -addext 'keyUsage=critical,keyCertSign,cRLSign' `
        -addext 'nameConstraints=critical,permitted;IP:192.168.4.1/255.255.255.255,permitted;DNS:mi-wifi-bridge.invalid'
}

$csr = Join-Path $caDir 'server.csr'
$ext = Join-Path $caDir 'server.ext'
@'
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=serverAuth
subjectAltName=IP:192.168.4.1
authorityKeyIdentifier=keyid
'@ | Set-Content -Path $ext -Encoding ascii

Invoke-OpenSsl req -new -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -sha256 `
    -subj '/CN=mi-wifi-bridge ESP32' -keyout (Join-Path $outDir 'server.key') -out $csr
Invoke-OpenSsl x509 -req -sha256 -days 825 -in $csr -CA $caCrt -CAkey $caKey `
    -set_serial "0x$([guid]::NewGuid().ToString('N'))" -extfile $ext -out (Join-Path $outDir 'server.crt')

Copy-Item $caCrt (Join-Path $outDir 'ca.crt') -Force
Remove-Item $csr, $ext

Invoke-OpenSsl verify -CAfile $caCrt (Join-Path $outDir 'server.crt')
Write-Output "Certificados em $outDir. Guarde $caKey e não a compartilhe."
