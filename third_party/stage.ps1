$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$stage = Join-Path $PSScriptRoot 'stage'
$runtime = Join-Path $root 'apps/launcher/src-tauri/runtime'
New-Item -ItemType Directory -Force $stage,$runtime | Out-Null
function Get-Verified([string]$Url,[string]$Name,[string]$Hash) {
  $file = Join-Path $stage $Name
  if (!(Test-Path $file) -or (Get-FileHash $file).Hash -ne $Hash) {
    Invoke-WebRequest -Uri $Url -OutFile $file -MaximumRetryCount 3
  }
  if ((Get-FileHash $file).Hash -ne $Hash) { throw "Integrity failure for $Name" }
  return $file
}
$ref = 'eaf836e2c7c2484e648f74603c31ea94f02847c8'
$repo = 'EOS-Contrib/eos_plugin_for_unity'
$headers = Join-Path $stage 'sdk'
if (!(Test-Path "$headers/.git")) {
    git init -q $headers
    git -C $headers remote add origin "https://github.com/$repo.git"
}
$env:GIT_LFS_SKIP_SMUDGE='1'
git -C $headers sparse-checkout set lib/NativeCode/third_party/eos_sdk/include
if ($LASTEXITCODE) { throw 'SDK sparse checkout failed' }
git -C $headers fetch -q --filter=blob:none --depth=1 origin $ref
if ($LASTEXITCODE) { throw 'SDK header fetch failed' }
git -C $headers checkout -q --force --detach $ref
if ($LASTEXITCODE -or (git -C $headers rev-parse HEAD) -ne $ref) { throw 'Wrong SDK revision' }
$dll = Get-Verified "https://media.githubusercontent.com/media/$repo/$ref/Assets/Plugins/Windows/x64/EOSSDK-Win64-Shipping.dll" 'EOSSDK-Win64-Shipping.dll' 'b3424fefc43acee976e6e507c3d2ab3cdbe3e73ec55175956f05a6baf9622c2d'
$wintun = Get-Verified 'https://www.wintun.net/builds/wintun-0.14.1.zip' 'wintun.zip' '07c256185d6ee3652e09fa55c0b673e2624b565e02c4b9091c79ca7d2f24ef51'
$loader = Get-Verified 'https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/download/v10.1.3/Ultimate-ASI-Loader-NoPDB.zip' 'loader.zip' '388e95f7e9790e39945c25c103fb63e7f970b62df1b84c69ece1e374c0fe42f7'
Expand-Archive $wintun -DestinationPath $stage -Force
Expand-Archive $loader -DestinationPath "$stage/loader" -Force
Copy-Item "$stage/loader/dinput8.dll" "$runtime/loader.dll" -Force
Copy-Item "$stage/wintun/bin/amd64/wintun.dll",$dll,"$PSScriptRoot/Wintun-LICENSE.txt","$PSScriptRoot/ASI-Loader-LICENSE.txt","$root/THIRD_PARTY_NOTICES.md" $runtime -Force
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
# Use the x64 redistributable directory from the build toolchain, never System32.
# A clean installation of Windows may have no global VC++ runtime.
$vcRuntime = @('msvcp140.dll','vcruntime140.dll','vcruntime140_1.dll')
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC14*.CRT" -Directory |
    Where-Object { Test-Path (Join-Path $_.FullName 'vcruntime140_1.dll') } |
    Sort-Object FullName -Descending | Select-Object -First 1
if (!$crt) { throw 'Install the MSVC x64 C++ redistributable files with Visual Studio Build Tools' }
foreach ($name in $vcRuntime) {
    $source = Join-Path $crt.FullName $name
    $signature = Get-AuthenticodeSignature -FilePath $source
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notlike '*Microsoft Corporation*') {
        throw "Unexpected redistribution file signature for $name"
    }
    Copy-Item -LiteralPath $source -Destination (Join-Path $runtime $name) -Force
}
$vc = "$vs\VC\Auxiliary\Build\vcvarsall.bat"
Push-Location $stage
try {
    $x86 = "call `"$vc`" x86 && cl /nologo /utf-8 /std:c11 /MT /O2 /LD `"$root/native/sr2-hook/discovery.c`" /link /IMPLIB:hook.lib /OUT:`"$runtime/SR2-EOS-LAN.asi`" iphlpapi.lib ws2_32.lib"
    cmd.exe /d /c $x86
    if ($LASTEXITCODE) { throw 'x86 hook build failed' }
    $src = "$root/native/tunnel"
    $x64 = "call `"$vc`" x64 && lib /nologo /machine:x64 /def:`"$src/eos.def`" /out:eos.lib && cl /nologo /utf-8 /std:c11 /MT /O2 /I`"$headers/lib/NativeCode/third_party/eos_sdk/include`" /I`"$stage/wintun/include`" `"$src/bridge.c`" `"$src/tunnel.c`" /Fe:`"$runtime/ultor-tunnel.exe`" /link eos.lib iphlpapi.lib ws2_32.lib winmm.lib"
    cmd.exe /d /c $x64
    if ($LASTEXITCODE) { throw 'x64 bridge build failed' }
} finally { Pop-Location }
foreach ($name in (@('SR2-EOS-LAN.asi','loader.dll','ultor-tunnel.exe','wintun.dll','EOSSDK-Win64-Shipping.dll') + $vcRuntime)) {
    $bytes = [IO.File]::ReadAllBytes((Join-Path $runtime $name))
    $arch = [BitConverter]::ToUInt16($bytes,[BitConverter]::ToInt32($bytes,60)+4)
    $expected = if ($name -in @('SR2-EOS-LAN.asi','loader.dll')) {332} else {34404}
    if ($arch -ne $expected) { throw "Bad architecture for $name" }
}
