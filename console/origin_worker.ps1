param(
    [string]$ScriptPath,
    [Parameter(Mandatory)][string]$JobPath,
    [switch]$ShowProject
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$directory = [IO.Path]::GetDirectoryName($JobPath)
$origin = New-Object -ComObject Origin.Application
if ($ShowProject) {
    try {
        if (-not $origin.Load($JobPath, $false)) { throw 'Origin could not open this project.' }
        $origin.Visible = 1
    } catch {
        $origin.Exit() | Out-Null
        throw
    } finally {
        [void][Runtime.InteropServices.Marshal]::ReleaseComObject($origin)
    }
    return
}
function Invoke-OriginMacro([string]$argument, [string]$response) {
    $answer = Join-Path $directory $response
    $macro = 'run -pyf "{0}" "{1}" {2};' -f $ScriptPath, $JobPath, $argument
    if (-not $origin.Execute($macro)) { throw 'Origin rejected the LabTalk macro.' }
    $origin.Run() | Out-Null
    $until = (Get-Date).AddMinutes(5)
    while (-not (Test-Path -LiteralPath $answer)) {
        if ((Get-Date) -gt $until) { throw 'Origin did not finish the Python export within five minutes.' }
        Start-Sleep -Milliseconds 250
    }
    $result = Get-Content -LiteralPath $answer -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($result.error) { throw $result.error }
    $result
}
try {
    $result = Invoke-OriginMacro '' 'origin-result.json'
    if (-not $origin.Load([string]$result.project, $true)) { throw 'Origin could not reopen the project.' }
    $verification = Invoke-OriginMacro 'verify' 'origin-verified.json'
    if ($verification.graphs.Count -lt 1) { throw 'The reopened Origin project contains no graphs.' }
    Write-Output ("Origin reopened {0} editable graphs: {1}" -f $verification.graphs.Count,
                   ($verification.graphs -join ', '))
} finally {
    $origin.Exit() | Out-Null
    [void][Runtime.InteropServices.Marshal]::ReleaseComObject($origin)
}
