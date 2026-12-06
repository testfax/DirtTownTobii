param(
    [string]$ProfileDirectory = '',
    [ValidateSet('Native', 'GameHub')]
    [string]$Mode = 'Native'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$stagedPath = $null

try {
    $profileName = if ($Mode -eq 'GameHub') { 'DirtTownTobii-GameHub.ini' } else { 'DirtTownTobii.ini' }
    $sourcePath = Join-Path (Join-Path $PSScriptRoot 'profiles') $profileName
    if (-not (Test-Path -LiteralPath $sourcePath -PathType Leaf)) {
        throw ('profiles\' + $profileName + ' is missing. Extract the complete DirtTownTobii ZIP first.')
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
    $destinationPath = Join-Path $destinationDirectory $profileName
    $alreadyInstalled = $false
    if (Test-Path -LiteralPath $destinationPath -PathType Leaf) {
        $sourceHash = (Get-FileHash -LiteralPath $sourcePath -Algorithm SHA256).Hash
        $destinationHash = (Get-FileHash -LiteralPath $destinationPath -Algorithm SHA256).Hash
        $alreadyInstalled = $sourceHash -eq $destinationHash
    }

    if ($alreadyInstalled) {
        Write-Host ($profileName + ' is already installed.') -ForegroundColor Green
    }
    else {
        $uniqueSuffix = [Guid]::NewGuid().ToString('N').Substring(0, 8)
        $stagedPath = Join-Path $destinationDirectory ($profileName + '.' + $uniqueSuffix + '.tmp')
        [IO.File]::Copy($sourcePath, $stagedPath, $false)
        if (Test-Path -LiteralPath $destinationPath -PathType Leaf) {
            $backupName = $profileName + '.backup-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') + '-' + $uniqueSuffix
            $backupPath = Join-Path $destinationDirectory $backupName
            # Replace atomically while retaining the previous named profile.
            [IO.File]::Replace($stagedPath, $destinationPath, $backupPath)
            Write-Host ('Previous ' + $profileName + ' backed up to: ' + $backupPath)
        }
        else {
            [IO.File]::Move($stagedPath, $destinationPath)
        }
        $stagedPath = $null
        Write-Host ($profileName + ' installed.') -ForegroundColor Green
    }

    Write-Host ('Profile folder: ' + $destinationDirectory)
    Write-Host ''
    if ($Mode -eq 'GameHub') {
        Write-Host '1. Set up your tracker in Tobii Game Hub 5 and keep Game Hub running.'
        Write-Host '2. Configure Game Hub to send to OpenTrack. This profile listens on UDP 4242.'
        Write-Host '3. Open OpenTrack, select DirtTownTobii-GameHub.ini, and click Start.'
        Write-Host '4. Check that raw and game tracking values change, then use Steam Play or your normal game icon.'
        Write-Host ''
        Write-Host 'Input: UDP over network | Output: freetrack 2.0 Enhanced | Filter: empty'
        Write-Host 'The mod detects FreeTrack automatically. Tobii Experience is not needed for Tracker 6.'
    }
    else {
        Write-Host '1. Exit Tobii Game Hub from its tray icon; keep Tobii Experience running.'
        Write-Host '2. Open OpenTrack, select DirtTownTobii.ini, and click Start.'
        Write-Host '3. Leave OpenTrack running, then use Steam Play or your normal game icon.'
        Write-Host ''
        Write-Host 'Input: Tobii Eye Tracker | Output: UDP over network | Filter: empty'
    }
    Write-Host 'Your other OpenTrack profiles, joystick settings, and Gremlin settings were not changed.'
    Write-Host 'Set the Steam Launch Option from START-HERE.txt before starting Dirt Town.'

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
