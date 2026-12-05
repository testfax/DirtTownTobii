param(
    [string]$ProfileDirectory = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$stagedPath = $null

try {
    $sourcePath = Join-Path $PSScriptRoot 'profiles\DirtTownTobii.ini'
    if (-not (Test-Path -LiteralPath $sourcePath -PathType Leaf)) {
        throw 'profiles\DirtTownTobii.ini is missing. Extract the complete DirtTownTobii ZIP first.'
    }

    if ([string]::IsNullOrWhiteSpace($ProfileDirectory)) {
        $documentsPath = [Environment]::GetFolderPath([Environment+SpecialFolder]::MyDocuments)
        if ([string]::IsNullOrWhiteSpace($documentsPath)) {
            throw 'Windows did not return a Documents folder. Run this script with -ProfileDirectory and the OpenTrack configuration directory.'
        }
        $ProfileDirectory = Join-Path $documentsPath 'opentrack-2.3'
    }

    $destinationDirectory = [IO.Path]::GetFullPath([Environment]::ExpandEnvironmentVariables($ProfileDirectory))
    [IO.Directory]::CreateDirectory($destinationDirectory) | Out-Null
    $destinationPath = Join-Path $destinationDirectory 'DirtTownTobii.ini'
    $alreadyInstalled = $false
    if (Test-Path -LiteralPath $destinationPath -PathType Leaf) {
        $sourceHash = (Get-FileHash -LiteralPath $sourcePath -Algorithm SHA256).Hash
        $destinationHash = (Get-FileHash -LiteralPath $destinationPath -Algorithm SHA256).Hash
        $alreadyInstalled = $sourceHash -eq $destinationHash
    }

    if ($alreadyInstalled) {
        Write-Host 'DirtTownTobii.ini is already installed.' -ForegroundColor Green
    }
    else {
        $uniqueSuffix = [Guid]::NewGuid().ToString('N').Substring(0, 8)
        $stagedPath = Join-Path $destinationDirectory ('DirtTownTobii.' + $uniqueSuffix + '.tmp')
        [IO.File]::Copy($sourcePath, $stagedPath, $false)
        if (Test-Path -LiteralPath $destinationPath -PathType Leaf) {
            $backupName = 'DirtTownTobii.ini.backup-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') + '-' + $uniqueSuffix
            $backupPath = Join-Path $destinationDirectory $backupName
            # Replace atomically while retaining the previous named profile.
            [IO.File]::Replace($stagedPath, $destinationPath, $backupPath)
            Write-Host ('Previous DirtTownTobii profile backed up to: ' + $backupPath)
        }
        else {
            [IO.File]::Move($stagedPath, $destinationPath)
        }
        $stagedPath = $null
        Write-Host 'DirtTownTobii.ini installed.' -ForegroundColor Green
    }

    Write-Host ('Profile folder: ' + $destinationDirectory)
    Write-Host ''
    Write-Host '1. Exit Tobii Game Hub from its tray icon; keep Tobii Experience running.'
    Write-Host '2. Open OpenTrack, select DirtTownTobii.ini, and click Start.'
    Write-Host '3. Leave OpenTrack running, then launch the mod.'
    Write-Host ''
    Write-Host 'Input: Tobii Eye Tracker | Output: UDP over network | Filter: empty'
    Write-Host 'Your other OpenTrack profiles, joystick settings, and Gremlin settings were not changed.'

    try {
        Invoke-Item -LiteralPath $destinationDirectory
    }
    catch {
        Write-Host ('Open the profile folder shown above if needed. Folder window could not be opened: ' + $_.Exception.Message)
    }
}
catch {
    Write-Host ('Profile installation failed: ' + $_.Exception.Message) -ForegroundColor Red
    exit 1
}
finally {
    if ($null -ne $stagedPath -and (Test-Path -LiteralPath $stagedPath -PathType Leaf)) {
        Remove-Item -LiteralPath $stagedPath -Force -ErrorAction SilentlyContinue
    }
}
