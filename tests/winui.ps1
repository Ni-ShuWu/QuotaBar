# Run from PowerShell 7 against a fresh local --demo session.
param([Parameter(Mandatory)][int]$AppPid)
$PassName = [guid]::NewGuid().ToString("N")
$previousWorkflow = $env:WINAPP_UI_WORKFLOW_ID
$outputDirectory = Join-Path $PSScriptRoot "../build/ui"
New-Item -ItemType Directory -Force -Path $outputDirectory | Out-Null
$ErrorActionPreference = 'Stop'
$env:WINAPP_UI_WORKFLOW_ID = [guid]::NewGuid().ToString('N')
$results = [Collections.Generic.List[object]]::new()
$shots = [Collections.Generic.List[string]]::new()
function Invoke-WinAppChecked([string[]]$Arguments) {
    $result = @(& winapp @Arguments)
    if ($LASTEXITCODE -ne 0) { throw "$Arguments failed $result" }
    $result
}
function Invoke-Ui([string[]]$Arguments, [string]$Window) {
    $selector = if ($Window) { @('-w',$Window) } else { @('-a',"$AppPid") }
    Invoke-WinAppChecked (@('ui') + $Arguments + $selector)
}
function Test-UI([string]$Name,[scriptblock]$Script) {
    try {
        & $Script | Out-Null
        $results.Add(@{name=$Name; status='PASS'})
    } catch { $results.Add(@{name=$Name; status='FAIL'; detail="$_"}) }
}
function Save-Screenshot([string]$name) {
    $path = Join-Path $outputDirectory "$PassName-$name.png"
    if (Test-Path -LiteralPath $path) { throw 'Screenshot exists' }
    Invoke-Ui @('screenshot','--output',$path) -Window $hwnd | Out-Null
    if ((Get-Item -LiteralPath $path).Length -eq 0) { throw 'No image' }
    $shots.Add($path)
}
try {
    $windows = @(Invoke-Ui @('list-windows','--json') | ConvertFrom-Json)
    $hwnd = [string]($windows | Where-Object title -eq 'QuotaBar' | Select-Object -First 1).hwnd
    if (!$hwnd) { throw 'No app window' }

    Invoke-Ui @('wait-for','PART_SubtitleText','--value','离线演示','-t','3000')
    Test-UI 'Dashboard loaded' {
        Invoke-Ui @('invoke','Codex · Personal 32.5%')
        Invoke-Ui @('wait-for','CurrentAccount','--value','Codex · Personal','-t','3000')
        if (((Invoke-Ui @('inspect','--depth','6','--json')) -join '') -notmatch '"name":\s*"32\.5%"') { throw 'Expected 32.5%' }
        Save-Screenshot 'normal'
    }
    Test-UI 'Privacy' {
        Invoke-Ui @('invoke','Privacy')
        Invoke-Ui @('wait-for','CurrentAccount','--value','账号','--contains','-t','3000')
        Save-Screenshot 'privacy'
        Invoke-Ui @('invoke','Privacy')
        Invoke-Ui @('wait-for','CurrentAccount','--value','Personal','--contains','-t','3000')
    }
    Test-UI 'Select and pin' {
        Invoke-Ui @('invoke','Codex · Work 32.5%    79.9%')
        Invoke-Ui @('wait-for','CurrentAccount','--value','Codex · Work','-t','3000')
        Invoke-Ui @('invoke','Pin')
        Invoke-Ui @('wait-for','Pin','-p','Name','--value','取消固定','--contains','-t','3000')
        Save-Screenshot 'work'
        Invoke-Ui @('invoke','Pin')
        Invoke-Ui @('invoke','Refresh')
        Invoke-Ui @('wait-for','Codex · Work 32.5%    79.9%','-t','3000')
    }
    Test-UI 'Switch usage mode' {
        Invoke-Ui @('invoke','More')
        Invoke-Ui @('invoke','Mode')
        Invoke-Ui @('wait-for','Heading','--value','已用额度','-t','3000')
        Invoke-Ui @('invoke','More')
        Invoke-Ui @('invoke','Mode')
        Invoke-Ui @('wait-for','Heading','--value','剩余额度','-t','3000')
    }
} catch { $results.Add(@{name='Setup';status='FAIL';detail="$_"}) }
finally {
    try { Invoke-WinAppChecked @('ui','yield') }
    finally { $env:WINAPP_UI_WORKFLOW_ID = $previousWorkflow }
}
$report = @{appPid=$AppPid;target='local'; results=$results.ToArray();screenshots=$shots.ToArray()}
$report | ConvertTo-Json -Depth 5 | Tee-Object -FilePath (Join-Path $outputDirectory "$PassName-result.json")
if ($results.status -contains 'FAIL') {exit 1}
