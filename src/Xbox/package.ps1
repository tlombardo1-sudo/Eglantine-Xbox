# SPDX-License-Identifier: GPL-3.0-or-later
# Packs the built UWP exe into a signed .appx for Xbox Dev Mode sideloading.
#   pwsh src/Xbox/package.ps1 -ExePath build-xbox/Release/EglantineXbox.exe -OutDir build-xbox/appx

param(
    [Parameter(Mandatory)] [string] $ExePath,
    [Parameter(Mandatory)] [string] $OutDir,
    [string] $PfxPassword = "EglantineXbox123!"
)

$ErrorActionPreference = "Stop"
$srcDir = $PSScriptRoot
$exe = Get-Item $ExePath
$layout = Join-Path $OutDir "layout"
New-Item -ItemType Directory -Force -Path "$layout\Assets" | Out-Null
Copy-Item $exe.FullName $layout -Force

# Placeholder tile images.
Add-Type -AssemblyName System.Drawing
$sizes = @{ "StoreLogo.png" = 50, 50; "Square150x150Logo.png" = 150, 150; "Square44x44Logo.png" = 44, 44;
            "Wide310x150Logo.png" = 310, 150; "SplashScreen.png" = 620, 300 }
foreach ($item in $sizes.GetEnumerator()) {
    $bmp = New-Object System.Drawing.Bitmap $item.Value[0], $item.Value[1]
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::FromArgb(16, 20, 24))
    $bmp.Save("$layout\Assets\$($item.Key)", [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
}

# Manifest: fill in the executable name.
$manifest = (Get-Content (Join-Path $srcDir "Package.appxmanifest") -Raw).Replace('$targetnametoken$', $exe.BaseName)
Set-Content -Path "$layout\AppxManifest.xml" -Value $manifest -Encoding UTF8

# Newest Windows SDK tools.
function Find-SdkTool($name) {
    Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Filter $name -Recurse |
        Where-Object { $_.FullName -match "\\x64\\" -and $_.FullName -match "\\10\.0\.\d+\.\d+\\" } |
        Sort-Object { [version]($_.FullName -replace '.*\\(10\.0\.\d+\.\d+)\\.*', '$1') } -Descending |
        Select-Object -First 1 -ExpandProperty FullName
}
$makeAppx = Find-SdkTool "makeappx.exe"
$signTool = Find-SdkTool "signtool.exe"
Write-Host "MakeAppx: $makeAppx"
Write-Host "SignTool: $signTool"

# Self-signed dev certificate whose subject matches the manifest Publisher.
$publisher = ([xml]$manifest).Package.Identity.Publisher
$cert = New-SelfSignedCertificate -Type Custom -Subject $publisher -KeyUsage DigitalSignature `
    -FriendlyName "Eglantine Xbox Dev Certificate" -CertStoreLocation "Cert:\CurrentUser\My" `
    -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}")
$pfx = Join-Path $OutDir "EglantineXbox.pfx"
$secure = ConvertTo-SecureString -String $PfxPassword -Force -AsPlainText
Export-PfxCertificate -Cert $cert -FilePath $pfx -Password $secure | Out-Null
Export-Certificate -Cert $cert -FilePath (Join-Path $OutDir "EglantineXbox.cer") | Out-Null

$appx = Join-Path $OutDir "Eglantine.Xbox_1.0.0.0_x64.appx"
& $makeAppx pack /d $layout /p $appx /nv /o
if ($LASTEXITCODE -ne 0) { throw "MakeAppx failed ($LASTEXITCODE)" }
& $signTool sign /fd SHA256 /f $pfx /p $PfxPassword $appx
if ($LASTEXITCODE -ne 0) { throw "SignTool failed ($LASTEXITCODE)" }
Remove-Item $pfx -Force

# Framework dependency: upload this alongside the app in the Device Portal if it asks for dependencies.
$vclibs = "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows Kits\10\ExtensionSDKs\Microsoft.VCLibs\14.0\Appx\Retail\x64\Microsoft.VCLibs.x64.14.00.appx"
if (Test-Path $vclibs) { Copy-Item $vclibs $OutDir -Force } else { Write-Warning "VCLibs appx not found at $vclibs" }
Write-Host "Built $appx"
