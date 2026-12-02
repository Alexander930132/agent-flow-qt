param(
    [Parameter(Mandatory = $true)][string]$QtRoot,
    [string]$BuildDirectory = 'build',
    [string]$Destination = 'dist/PsdReadOnly-win64'
)

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$deploy = Join-Path $QtRoot 'bin/windeployqt.exe'
function ProjectPath([string]$Path) {
    if (![IO.Path]::IsPathRooted($Path)) { $Path = Join-Path $project $Path }
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
}
$buildPath = ProjectPath $BuildDirectory
$outputPath = ProjectPath $Destination
$builtExe = Join-Path $buildPath 'Release/PsdReadOnly.exe'
if (!(Test-Path -LiteralPath $builtExe -PathType Leaf) -or !(Test-Path -LiteralPath $deploy -PathType Leaf)) {
    throw 'Build the Release x64 target and pass a valid Qt installation to -QtRoot.'
}

New-Item -ItemType Directory -Path $outputPath -Force | Out-Null
$exe = Join-Path $outputPath 'PsdReadOnly.exe'
Copy-Item -LiteralPath $builtExe -Destination $exe

& $deploy --release --no-translations --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler --no-compiler-runtime `
    --skip-plugin-types 'generic,imageformats,networkinformation,styles,tls' $exe
if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath (Join-Path $outputPath 'platforms/qwindows.dll'))) {
    throw 'Qt deployment did not complete.'
}

Copy-Item -LiteralPath (Join-Path $project 'examples/1hz-demo.psdlog') -Destination $outputPath
Copy-Item -LiteralPath (Join-Path $project 'README.md') -Destination $outputPath
$docsPath = Join-Path $outputPath 'docs'
New-Item -ItemType Directory -Path $docsPath -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $project 'docs/art-ai.md') -Destination $docsPath
Copy-Item -LiteralPath (Join-Path $project 'docs/qt-for-labview.md') -Destination $docsPath
Get-Item -LiteralPath $exe
