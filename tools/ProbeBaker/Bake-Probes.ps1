[CmdletBinding()]
param(
    [switch]$Build,
    [switch]$Plan,
    [switch]$All,
    [string]$Probe,
    [ValidateRange(1000,65534)][int]$World
)
$ErrorActionPreference = 'Stop'
$buildDir = Join-Path $PSScriptRoot '..\..\build\ProbeBaker'
if (!$Plan -and ($Build -or !(Test-Path "$buildDir\WorldServer.exe") -or !(Test-Path "$buildDir\ProbeTravel.dll"))) {
    python -B "$PSScriptRoot\build.py"
    if ($LASTEXITCODE) { throw "Probe baker build failed ($LASTEXITCODE)" }
}
$options = @()
if ($Plan) { $options += '--plan' }
if ($All) { $options += '--all' }
if ($Probe) { $options += @('--probe',$Probe) }
if ($World) { $options += @('--world',$World) }
python -B "$PSScriptRoot\runner.py" @options
if ($LASTEXITCODE) { throw "Probe travel failed ($LASTEXITCODE)" }
