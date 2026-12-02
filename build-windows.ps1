param(
    [Parameter(Mandatory)][string]$Geant4Home
)

$ErrorActionPreference = 'Stop'
$geant4 = (Resolve-Path -LiteralPath $Geant4Home).Path
$geant4Cmake = Join-Path $geant4 'lib/cmake/Geant4'
if (-not (Test-Path -LiteralPath (Join-Path $geant4Cmake 'Geant4Config.cmake'))) {
    throw "Geant4Config.cmake not found in $geant4Cmake"
}
$cmake = (Get-Command cmake.exe -ErrorAction Stop).Source
Get-Command ninja.exe, cl.exe -ErrorAction Stop | Out-Null

$models = @{
    'TungstenAuDiffraction' = '-DTUNGSTEN_AU_WITH_VIS=ON'
    'AuSingleCrystalElectronDiffraction' = '-DAU_ELECTRON_WITH_VIS=ON'
    'AuElectronDiffraction' = '-DAU_ELECTRON_WITH_VIS=ON'
}
foreach ($model in ($models.Keys | Sort-Object)) {
    $source = Join-Path $PSScriptRoot $model
    $build = Join-Path $source 'build-win'
    & $cmake -S $source -B $build -G 'Ninja Multi-Config' "-DGeant4_DIR=$geant4Cmake" $models[$model]
    if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed for $model" }
    & $cmake --build $build --config Release --parallel
    if ($LASTEXITCODE -ne 0) { throw "Build failed for $model" }
}
