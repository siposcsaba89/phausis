# Tries the version for Windows on ARM on a rented computer of GitHub: the test programs, the installer, a start and the removal.
# It changes the system, so it runs only there. -OnlyTests runs only the test programs, and works anywhere.
# -OnlyProgram FOLDER tries phausis-cli of a program folder on the artificial photo, also anywhere.
param([string]$Tests, [string]$Installer, [string]$Driver, [string]$Version, [switch]$OnlyTests, [string]$OnlyProgram)

$ErrorActionPreference = 'Stop'
$EXPECTED_COLOURS = 123, 123, 123, 41, 144, 0, 152, 134, 0, 0, 129, 148, 111, 134, 66, 63, 133, 107, 198, 198, 198, 138, 217, 30, 233, 207, 0, 69, 205, 217, 191, 206, 137, 145, 207, 184,
    237, 237, 237, 203, 250, 108, 255, 240, 173, 160, 243, 249, 234, 242, 193, 202, 243, 227, 254, 254, 254, 240, 254, 192, 255, 249, 225, 236, 254, 254, 253, 255, 231, 238, 255, 249
$failed = [Collections.Generic.List[string]]::new()
$summary = [Collections.Generic.List[string]]::new()

function Write-Result([string]$Name, [bool]$Passed, [string]$Detail) {
    $summary.Add("| $Name | $($Passed ? 'passed' : '**failed**') | $Detail |")
    "$($Passed ? 'PASSED' : 'FAILED') $Name $Detail"
    if (-not $Passed) { $failed.Add($Name) }
}

function Invoke-Limited([string]$Program, [string[]]$Arguments, [int]$Minutes) {
    $output = New-TemporaryFile; $errors = New-TemporaryFile
    $options = @{ FilePath = $Program; WorkingDirectory = (Split-Path $Program); PassThru = $true; NoNewWindow = $true
        RedirectStandardOutput = $output; RedirectStandardError = $errors }
    if ($Arguments) { $options.ArgumentList = $Arguments }
    $process = Start-Process @options
    $null = $process.Handle
    $ended = $process.WaitForExit($Minutes * 60000)
    if (-not $ended) { $process.Kill($true); $process.WaitForExit() }
    [pscustomobject]@{ Code = $ended ? $process.ExitCode : 'timeout'; Text = @(Get-Content $output) + @(Get-Content $errors) }
}

# colours.dng has 24 even fields of 40 pixels and is no real photo. The expected values come from the x64 program.
function Test-CommandLine([string]$Folder, [string]$Original) {
    $work = Join-Path ([IO.Path]::GetTempPath()) "phausis árm test $([guid]::NewGuid())"
    New-Item -ItemType Directory "$work\out" | Out-Null
    Copy-Item $Original $work
    $photo = "$work\colours.dng"
    $call = {
        $script:answer = (& "$Folder\phausis-cli.exe" @args 2>$null) -join "`n"
        if ($LASTEXITCODE -ne 0) { throw "phausis-cli $($args[0]) ended with $LASTEXITCODE" }
    }
    try {
        & $call get_photo_info $photo
        Write-Result 'Read a photo' ($answer -match 'width: 240' -and $answer -match 'model: Test Photo') ''
        & $call set_params $photo --exposure 0.5 --contrast 20 --saturation 10
        & $call get_edit $photo
        $profile_name = [regex]::Match($answer, 'profile: (\S+)').Groups[1].Value
        Write-Result 'Change settings' ($answer -match 'exposure: 0\.5(\n|$)' -and $answer -match 'contrast: 20(\n|$)') ''
        Write-Result 'Same name of the colour profile as on x64' ($profile_name -eq 'embedded-97e5f4580816f552@1') $profile_name
        & $call undo $photo
        & $call get_edit $photo
        $undone = $answer -match 'exposure: 0(\n|$)'
        & $call redo $photo
        & $call get_edit $photo
        Write-Result 'Undo and redo' ($undone -and $answer -match 'exposure: 0\.5(\n|$)') ''
        & $call export_start $photo --folder "$work\out" --quality 100
        & $call export_start $photo --folder "$work\out" --format tiff
        Write-Result 'The raw file is unchanged' ((Get-FileHash $photo).Hash -eq (Get-FileHash $Original).Hash) ''
        Add-Type -AssemblyName System.Drawing
        foreach ($file in 'colours.jpg', 'colours.tif') {
            $picture = [Drawing.Bitmap]::new("$work\out\$file")
            $size = "$($picture.Width) x $($picture.Height)"
            $values = foreach ($row in 0..3) { foreach ($column in 0..5) { $c = $picture.GetPixel($column * 40 + 20, $row * 40 + 20); $c.R; $c.G; $c.B } }
            $picture.Dispose()
            $largest = (0..71 | ForEach-Object { [Math]::Abs($values[$_] - $EXPECTED_COLOURS[$_]) } | Measure-Object -Maximum).Maximum
            if ($largest -gt 2) { "Colours of ${file}: $($values -join ', ')" }
            Write-Result "Export $file" ($size -eq '240 x 160' -and $largest -le 2) "$size, largest difference to x64: $largest of 255"
        }
    } catch {
        Write-Result 'phausis-cli with a photo' $false "$_"
    } finally {
        Remove-Item $work -Recurse -Force -ErrorAction Ignore
    }
}

if ($OnlyProgram) {
    Test-CommandLine $OnlyProgram "$PSScriptRoot\test_data\colours.dng"
    if ($failed) { throw "Failed: $($failed -join ', ')" }
    return
}

if (-not $OnlyTests) {
    if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'This changes the system. Use -OnlyTests on your own computer.' }
    if ($env:PROCESSOR_ARCHITECTURE -ne 'ARM64') { throw 'This is no ARM computer' }

    $screen = (Get-CimInstance Win32_VideoController | ForEach-Object Name) -join ', '
    $loader = Test-Path "$env:windir\System32\vulkan-1.dll"
    $summary.Add("| Computer | | $((Get-CimInstance Win32_Processor | Select-Object -First 1).Name), screen: $screen, Vulkan loader before the test: $loader |")

    # The loader ignores VK_DRIVER_FILES for an administrator, so the driver is registered like that of a graphics card.
    if (-not $loader) { Copy-Item "$Tests\vulkan-1.dll" "$env:windir\System32" }
    $key = 'HKLM:\SOFTWARE\Khronos\Vulkan\Drivers'
    New-Item $key -Force | Out-Null
    $list = Get-ChildItem $Driver -Recurse -Filter '*icd*.json' | Select-Object -First 1
    if (-not $list) { throw 'The software driver has no list for the loader' }
    New-ItemProperty $key -Name $list.FullName -Value 0 -PropertyType DWord -Force | Out-Null

    # The test programs look for the profiles, lenses and texts in the folder where they were built.
    $root = (Get-Content "$Tests\root.txt" -Raw).Trim()
    $drive = Split-Path $root -Qualifier
    if (-not (Test-Path "$drive\")) {
        New-Item -ItemType Directory C:\build-drive | Out-Null
        subst $drive C:\build-drive
    }
    New-Item -ItemType Directory -Force $root | Out-Null
    Copy-Item "$Tests\data\*" $root -Recurse -Force
}

# These read the source, which is not sent to the rented computer. The processor makes no difference to them.
$without = '--gtest_filter=-UiFiles.*:TextFiles.*:Layouts.*:Manual.*:CameraCode.*:FileAccess.PhotoFoldersAreReachedOnlyThroughTheFileSystem'
foreach ($program in Get-ChildItem "$Tests\programs" -Recurse -Filter '*_tests.exe' | Sort-Object { $_.Name -like '*gpu*' }, Name) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $run = Invoke-Limited $program.FullName @('--gtest_brief=1', $without) 8
    $counts = ($run.Text | Select-String '^\[==========\]|^\[  PASSED  \]|^\[  SKIPPED \] \d+ test' | ForEach-Object { $_.Line -replace '^\[[^\]]*\] ' }) -join ' '
    $passed = $run.Code -eq 0 -and $counts -match '[1-9]\d* tests? from'
    if (-not $passed) { $run.Text | Select-Object -Last 150 }
    Write-Result $program.BaseName $passed "$counts exit code $($run.Code), $([int]$clock.Elapsed.TotalSeconds) s"
}

if (-not $OnlyTests) {
    $quiet = '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART'
    $folder = "$env:LOCALAPPDATA\Programs\Phausis"
    $setup = Start-Process $Installer -ArgumentList $quiet -Wait -PassThru
    Write-Result 'Install' ($setup.ExitCode -eq 0 -and (Test-Path "$folder\phausis.exe")) "exit code $($setup.ExitCode)"

    $run = Invoke-Limited "$folder\phausis-cli.exe" @('--version') 1
    Write-Result 'phausis-cli --version' ($run.Code -eq 0 -and "$($run.Text)" -match [regex]::Escape($Version)) "$($run.Text)"
    $run = Invoke-Limited "$folder\phausis-cli.exe" @('list_params') 1
    Write-Result 'phausis-cli list_params' ($run.Code -eq 0 -and "$($run.Text)" -match 'exposure') "exit code $($run.Code)"

    Test-CommandLine $folder "$Tests\colours.dng"

    $window = Start-Process "$folder\phausis.exe" -PassThru
    $null = $window.Handle
    $logs = "$env:LOCALAPPDATA\Phausis\logs"
    foreach ($second in 1..90) {
        Start-Sleep 1
        $window.Refresh()
        if ($window.HasExited -or $window.MainWindowHandle -ne 0) { break }
    }
    Start-Sleep 10
    $window.Refresh()
    $log = @(Get-ChildItem $logs -Filter '*_window_*.log' -ErrorAction Ignore | Get-Content)
    $log | Select-Object -Last 60
    $shown = -not $window.HasExited -and $window.MainWindowHandle -ne 0 -and $window.Responding
    $chosen = ($log | Select-String 'Graphics, chosen: (.*)' | Select-Object -First 1).Matches.Groups[1].Value
    Write-Result 'Open the window' ($shown -and $chosen -and -not ($log -match 'cannot start')) "$chosen"
    if (-not $window.HasExited) {
        $null = $window.CloseMainWindow()
        $closed = $window.WaitForExit(30000)
        if (-not $closed) { $window.Kill() }
        Write-Result 'Close the window' ($closed -and $window.ExitCode -eq 0) "exit code $($closed ? $window.ExitCode : 'timeout')"
    }

    $removal = Start-Process "$folder\unins000.exe" -ArgumentList $quiet -Wait -PassThru
    foreach ($second in 1..20) { if (-not (Test-Path "$folder\phausis.exe")) { break }; Start-Sleep 1 }
    Write-Result 'Remove' ($removal.ExitCode -eq 0 -and -not (Test-Path "$folder\phausis.exe")) "exit code $($removal.ExitCode)"
}

$table = @('| Test | Result | Detail |', '|---|---|---|') + $summary
if ($env:GITHUB_STEP_SUMMARY) { $table >> $env:GITHUB_STEP_SUMMARY }
$table
if ($failed) { throw "Failed: $($failed -join ', ')" }
