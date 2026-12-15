$ErrorActionPreference = 'Stop'

$sourceRoot = $PSScriptRoot
$toolchainImage = 'psp-go-charge-limit-toolchain:local'

docker build -t $toolchainImage -f (Join-Path $sourceRoot 'Dockerfile.toolchain') $sourceRoot
if ($LASTEXITCODE -ne 0) { throw 'Toolchain image build failed.' }

docker run --rm `
    -v "${sourceRoot}:/work" `
    -w /work/tests `
    ghcr.io/pspdev/pspsdk:latest `
    sh -c 'make clean && make && ./test_charge_logic'
if ($LASTEXITCODE -ne 0) { throw 'Host charge-logic tests failed.' }

docker run --rm `
    -v "${sourceRoot}:/work" `
    -w /work `
    $toolchainImage `
    sh -c 'make clean && make -j2'
if ($LASTEXITCODE -ne 0) { throw 'PSP plugin build failed.' }

Get-FileHash -Algorithm SHA256 (Join-Path $sourceRoot 'gochargelimit.prx')
