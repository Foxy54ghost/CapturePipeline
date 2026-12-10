# Compile CapturePipeline (Release x64)
# Usage : .\build.ps1          -> Release
#         .\build.ps1 Debug    -> Debug
param([string]$Configuration = "Release")

$MSBuild = "C:\Program Files\Microsoft Visual Studio\18\Insiders\MSBuild\Current\Bin\MSBuild.exe"
$Project = Join-Path $PSScriptRoot "CapturePipeline.vcxproj"

Write-Host "Compilation de CapturePipeline ($Configuration)..." -ForegroundColor Cyan

& $MSBuild $Project /p:Configuration=$Configuration /p:Platform=x64 /v:minimal /nologo

if ($LASTEXITCODE -eq 0) {
    Write-Host "Compilation reussie : bin\$Configuration\CapturePipeline.exe" -ForegroundColor Green
} else {
    Write-Host "Compilation echouee (code $LASTEXITCODE)" -ForegroundColor Red
}

exit $LASTEXITCODE
