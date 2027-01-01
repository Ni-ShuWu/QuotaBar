# Run from PowerShell 7 after configuring the x64 CMake build.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$project = Join-Path $root 'src/QuotaBar.WinUI'
$build = Join-Path $root 'build'
$work = Join-Path $build 'portable'
$dist = Join-Path $root 'dist'
$cache = Get-Content "$build/CMakeCache.txt"
$cmake = ($cache -match '^CMAKE_COMMAND:INTERNAL=') -replace '^.*?=', ''
$vs = ($cache -match '^CMAKE_GENERATOR_INSTANCE:INTERNAL=') -replace '^.*?=', ''
$crt = Get-ChildItem "$vs/VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT" -Directory |
    Sort-Object { [version]$_.Parent.Parent.Name } -Descending | Select-Object -First 1
if (!$crt) { throw 'Install the Visual Studio x64 C++ redistributable components.' }

& $cmake --build $build --config MinSizeRel --target QuotaBarWinUI
if ($LASTEXITCODE) { throw 'Native build failed' }

# Keep the MSIX project defaults for development, but publish without package identity here.
$payload = Join-Path $work ([guid]::NewGuid().ToString('N'))
dotnet publish "$project/QuotaBar.WinUI.csproj" -c Release -r win-x64 -p:Platform=x64 `
    -p:WindowsPackageType=None -p:WindowsAppSDKSelfContained=true -p:SelfContained=true `
    "-p:BaseOutputPath=$work/bin/" "-p:PublishDir=$payload/"
if ($LASTEXITCODE) { throw 'WinUI publish failed' }
Copy-Item "$($crt.FullName)/*.dll" $payload
Copy-Item "$project/Assets/Square44x44Logo*.png" "$payload/Assets"
foreach ($file in 'QuotaBar.WinUI.exe','QuotaBar.exe','QuotaBar.WinUI.pri','Providers/0.png','Microsoft.ui.xaml.dll') {
    if (!(Test-Path "$payload/$file")) { throw "Missing $file" }
}

$zip = Join-Path $work 'payload.zip'
$archive = [IO.Compression.ZipArchive]::new([IO.File]::Create($zip), 'Create')
try {
    foreach ($file in Get-ChildItem $payload -Recurse -File -Exclude *.pdb) {
        $name = [IO.Path]::GetRelativePath($payload, $file.FullName).Replace('\','/')
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, $name) | Out-Null
    }
} finally { $archive.Dispose() }

New-Item -ItemType Directory -Force -Path $dist | Out-Null
$output = Join-Path $dist 'QuotaBar.exe'
& "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo /target:winexe /platform:x64 `
    /optimize+ /codepage:65001 /reference:System.IO.Compression.dll /reference:System.IO.Compression.FileSystem.dll `
    "/resource:$zip,payload.zip" "/win32icon:$project\Assets\AppIcon.ico" "/out:$output" "$PSScriptRoot\PortableLauncher.cs"
if ($LASTEXITCODE) { throw 'Launcher build failed' }
Get-Item $output
