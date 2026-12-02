param([string]$ClientDirectory = '', [switch]$Interactive)
$ErrorActionPreference = 'Stop'

function Get-RememberedGameFolder([string]$Preference = '') {
    if (-not $Preference) { $Preference = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'Dungeon Runners Launcher/folder.txt' }
    try {
        if (-not (Test-Path -LiteralPath $Preference -PathType Leaf) -or (Get-Item -LiteralPath $Preference).Length -gt 4096) { return '' }
        $path = [IO.File]::ReadAllText($Preference).Trim()
        if ([IO.Path]::IsPathRooted($path) -and (Test-Path -LiteralPath (Join-Path $path 'DungeonRunners.exe') -PathType Leaf)) { return [IO.Path]::GetFullPath($path) }
    } catch { }
    return ''
}

function Save-GameFolder([string]$Game, [string]$Preference = '') {
    if (-not $Preference) { $Preference = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'Dungeon Runners Launcher/folder.txt' }
    if (-not (Test-Path -LiteralPath (Join-Path $Game 'DungeonRunners.exe') -PathType Leaf)) { throw 'Game folder not found.' }
    $directory = [IO.Path]::GetDirectoryName($Preference)
    foreach ($path in @($directory,$Preference)) {
        if ((Test-Path -LiteralPath $path) -and ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Linked launcher preferences are not supported.' }
    }
    $null = [IO.Directory]::CreateDirectory($directory)
    $pending = Join-Path $directory ('folder-'+[Guid]::NewGuid().ToString('N')+'.tmp')
    try {
        [IO.File]::WriteAllText($pending,[IO.Path]::GetFullPath($Game),[Text.UTF8Encoding]::new($false))
        if (Test-Path -LiteralPath $Preference) { [IO.File]::Replace($pending,$Preference,[NullString]::Value) }
        else { [IO.File]::Move($pending,$Preference) }
    } finally { if (Test-Path -LiteralPath $pending) { Remove-Item -LiteralPath $pending -Force } }
}


function Get-AddonLicensePaths {
    @('Addons/Licenses/LICENSE.txt','Addons/Licenses/AardvarkUI-LICENSE.txt',
      'Addons/Licenses/AardvarkHook-LICENSE.txt','Addons/Licenses/AardvarkAudio-LICENSE.txt')
}

function Get-AddonLicenseBytes {
    $text = @'
MIT License

Copyright (c) 2026 MaxmilianBaron

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
'@
    return [Text.Encoding]::UTF8.GetBytes($text.Replace("`r",'')+"`n")
}

function Get-BytesHash([byte[]]$Bytes) {
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($algorithm.ComputeHash($Bytes)).Replace('-','').ToLowerInvariant() }
    finally { $algorithm.Dispose() }
}

function Get-ChildPath([string]$Root, [string]$Relative) {
    if ([IO.Path]::IsPathRooted($Relative) -or $Relative -match '(^|[\\/])\.\.?([\\/]|$)' -or $Relative -match ':') { throw 'Invalid package path.' }
    $base = [IO.Path]::GetFullPath($Root).TrimEnd('\') + '\'
    $result = [IO.Path]::GetFullPath((Join-Path $base $Relative))
    if (-not $result.StartsWith($base,[StringComparison]::OrdinalIgnoreCase)) { throw 'Package path is outside its folder.' }
    $cursor = $result
    while ($cursor.Length -gt $base.Length) {
        if ((Test-Path -LiteralPath $cursor) -and ((Get-Item -LiteralPath $cursor -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Linked files or folders are not supported.' }
        $cursor = [IO.Path]::GetDirectoryName($cursor)
    }
    return $result
}

function Test-ClientCompatibility([string]$Path, $Profile) {
    if ($null -eq $Profile -or $Profile.schema -ne 1 -or $Profile.minimumSize -lt 64 -or $Profile.maximumSize -lt $Profile.minimumSize -or $Profile.maximumSize -gt 33554432 -or @($Profile.ranges).Count -lt 1 -or @($Profile.ranges).Count -gt 512) { throw 'Invalid client compatibility profile.' }
    $end = 0L
    foreach ($range in $Profile.ranges) {
        if ($range.offset -isnot [ValueType] -or $range.length -isnot [ValueType] -or $range.offset -ne [Math]::Truncate([double]$range.offset) -or $range.length -ne [Math]::Truncate([double]$range.length) -or $range.offset -lt $end -or $range.length -le 0 -or $range.offset -gt $Profile.minimumSize-$range.length -or @($range.sha256).Count -lt 1 -or @($range.sha256).Count -gt 4 -or @($range.sha256 | Where-Object { $_ -isnot [string] -or $_ -cnotmatch '^[a-f0-9]{64}$' }).Count) { throw 'Invalid protected client range.' }
        $end = $range.offset+$range.length
    }
    $input = [IO.File]::OpenRead($Path)
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try {
        if ($input.Length -lt $Profile.minimumSize -or $input.Length -gt $Profile.maximumSize) { return $false }
        $bytes = New-Object byte[] ([int]$input.Length)
        $read = 0
        while ($read -lt $bytes.Length) { $count = $input.Read($bytes,$read,$bytes.Length-$read); if (-not $count) { throw 'Incomplete client image.' }; $read += $count }
        foreach ($range in $Profile.ranges) {
            $hash = [BitConverter]::ToString($algorithm.ComputeHash($bytes,[int]$range.offset,[int]$range.length)).Replace('-','').ToLowerInvariant()
            if ($hash -cnotin $range.sha256) { return $false }
        }
        return $true
    } finally { $algorithm.Dispose(); $input.Dispose() }
}

function Read-GameResource($Stream, $Entry) {
    if ($Entry.stored_size -lt 1 -or $Entry.stored_size -gt 2097152 -or $Entry.decoded_size -lt 1 -or $Entry.decoded_size -gt 2097152) { throw 'Invalid UI resource size.' }
    if ($Entry.package_offset -lt 0 -or $Entry.package_offset + $Entry.stored_size -gt $Stream.Length) { throw 'Incomplete game.pkg.' }
    $null = $Stream.Seek([long]$Entry.package_offset,[IO.SeekOrigin]::Begin)
    $stored = New-Object byte[] ([int]$Entry.stored_size)
    $read = 0
    while ($read -lt $stored.Length) {
        $count = $Stream.Read($stored,$read,$stored.Length-$read)
        if ($count -eq 0) { throw 'Incomplete game resource.' }
        $read += $count
    }
    if ((Get-BytesHash $stored) -ne $Entry.storedSha256) { throw ('Unsupported game resource: '+$Entry.name) }
    if ($Entry.flags -band 1) {
        if ($stored.Length -lt 6) { throw 'Invalid compressed resource.' }
        $input = [IO.MemoryStream]::new($stored,2,$stored.Length-6,$false)
        $inflater = [IO.Compression.DeflateStream]::new($input,[IO.Compression.CompressionMode]::Decompress)
        try {
            $decoded = New-Object byte[] ([int]$Entry.decoded_size)
            $read = 0
            while ($read -lt $decoded.Length) {
                $count = $inflater.Read($decoded,$read,$decoded.Length-$read)
                if ($count -eq 0) { throw 'Incomplete decompressed resource.' }
                $read += $count
            }
            if ($inflater.ReadByte() -ne -1) { throw 'Resource exceeds its expected size.' }
        } finally { $inflater.Dispose(); $input.Dispose() }
    } else { $decoded = $stored }
    if ($decoded.Length -ne $Entry.decoded_size -or (Get-BytesHash $decoded) -ne $Entry.decodedSha256) { throw 'Game UI resource verification failed.' }
    return ,$decoded
}

function New-LocalUiCache([string]$Game, $Metadata) {
    if ((Get-FileHash -LiteralPath (Join-Path $Game 'game.pki') -Algorithm SHA1).Hash.ToLowerInvariant() -ne $Metadata.pkiSha1) { throw 'This game data version is not supported.' }
    if (@($Metadata.entries).Count -notin @(7,9)) { throw 'Invalid resource manifest.' }
    $withWell = @($Metadata.entries).Count -eq 9
    $resources = @{}
    $stream = [IO.File]::OpenRead((Join-Path $Game 'game.pkg'))
    try {
        foreach ($entry in $Metadata.entries) {
            if ($resources.ContainsKey($entry.name)) { throw 'Duplicate resource.' }
            $resources[$entry.name] = Read-GameResource $stream $entry
        }
    } finally { $stream.Dispose() }
    $components = [Collections.Generic.List[byte[]]]::new()
    foreach ($name in @('InGameUI4','NewUI','Font_Outline')) {
        [byte[]]$raw = $resources[$name]
        $size = if ($name -eq 'InGameUI4') { 1024 } else { 512 }
        if ($raw.Length -lt 128+$size*$size -or [Text.Encoding]::ASCII.GetString($raw,0,4) -ne 'DDS ' -or [Text.Encoding]::ASCII.GetString($raw,84,4) -ne 'DXT3' -or [BitConverter]::ToInt32($raw,12) -ne $size -or [BitConverter]::ToInt32($raw,16) -ne $size) { throw 'Unsupported texture layout.' }
        $pixels = New-Object byte[] ($size*$size)
        [Array]::Copy($raw,128,$pixels,0,$pixels.Length)
        $components.Add($pixels)
    }
    [byte[]]$metrics = $resources['fonts\Font_Outline_Metrics']
    if ($metrics.Length -ne 512) { throw 'Unsupported font metrics.' }
    $advance = New-Object byte[] 256
    for ($i=0;$i -lt 256;$i++) { $advance[$i] = ([BitConverter]::ToUInt16($metrics,$i*2)+2) -band 255 }
    $components.Add($advance)
    $components.Add([byte[]]$resources['sylfaen'])
    if ($withWell) {
        foreach ($name in @('mapicon_wishingwell','Mystery_Wishing_Well_Icon')) {
            [byte[]]$raw = $resources[$name]
            if ($null -eq $raw -or $raw.Length -lt 128 -or [Text.Encoding]::ASCII.GetString($raw,0,4) -ne 'DDS ') { throw 'Missing well texture.' }
            $components.Add($raw)
        }
    }
    $output = [IO.MemoryStream]::new()
    $writer = [IO.BinaryWriter]::new($output)
    try {
        $writer.Write([Text.Encoding]::ASCII.GetBytes($(if ($withWell) { 'DRUI0002' } else { 'DRUI0001' })))
        foreach ($component in $components) { $writer.Write([uint32]$component.Length) }
        foreach ($component in $components) { $writer.Write($component) }
        $writer.Flush()
        $bytes = $output.ToArray()
    } finally { $writer.Dispose(); $output.Dispose() }
    if ($bytes.Length -ne $Metadata.size -or (Get-BytesHash $bytes) -ne $Metadata.sha256) { throw 'The local UI cache does not match this release.' }
    return ,$bytes
}

function Get-CompletedAddonBackup([string]$Game,[string]$Name) {
    if ($Name -cnotmatch '^[0-9]{8}-[0-9]{6}-[a-f0-9]{8}$') { throw 'Unknown backup name.' }
    $backup = Get-ChildPath $Game ('Addons/Backups/'+$Name)
    $record = Get-ChildPath $backup 'installation.json'
    $stat = Get-Item -LiteralPath $record -Force
    if ($stat.PSIsContainer -or $stat.Length -gt 65536) { throw 'Unknown backup metadata.' }
    $metadata = Get-Content -LiteralPath $record -Raw | ConvertFrom-Json
    if ($metadata.version -isnot [string] -or $metadata.version -cnotmatch '^[0-9][A-Za-z0-9._-]{0,63}$' -or $metadata.files -isnot [array] -or $metadata.files.Count -gt 70) { throw 'Unknown backup file list.' }
    $allowed = @(Get-AddonLicensePaths) + @('d3d9.dll','d3d9.previous.dll','Addons/Update.cmd','Addons/Update.sh','Addons/Update.command',
        'Addons/Runtime/Addons.dll','Addons/Runtime/ui.bin','Addons/Runtime/ui-resources.json','Addons/Runtime/Update.ps1','Addons/Runtime/macOS.py',
        'Addons/DamageMeter/DamageMeter.dll')
    $expected = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $directories = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $null = $expected.Add('installation.json')
    foreach ($entry in $metadata.files) {
        if ($entry.backup -isnot [string] -or -not $entry.backup.StartsWith($backup+'\',[StringComparison]::OrdinalIgnoreCase) -or $entry.existed -isnot [bool]) { throw 'Unknown backup file.' }
        $relative = $entry.backup.Substring($backup.Length+1).Replace('\','/')
        if ($relative -cnotin $allowed -and $relative -cnotmatch '^Addons/[A-Za-z0-9_-]+/addon\.ini$') { throw 'Unknown backup target.' }
        if (-not $seen.Add($relative) -or (Get-ChildPath $Game $relative) -ine $entry.destination -or (Get-ChildPath $backup $relative) -ine $entry.backup) { throw 'Invalid backup path.' }
        if ($entry.existed) { $null = $expected.Add($relative) }
        $parts = $relative.Split('/')
        for ($i=1; $i -lt $parts.Length; $i++) { $null = $directories.Add(($parts[0..($i-1)] -join '/')) }
    }
    $files = [Collections.Generic.List[string]]::new()
    $folders = [Collections.Generic.List[string]]::new()
    $queue = [Collections.Generic.Stack[string]]::new()
    $queue.Push($backup)
    while ($queue.Count) {
        $folder = $queue.Pop()
        $folders.Add($folder)
        foreach ($item in Get-ChildItem -LiteralPath $folder -Force) {
            if ($files.Count+$folders.Count+$queue.Count -ge 256 -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unknown backup content.' }
            $relative = $item.FullName.Substring($backup.Length+1).Replace('\','/')
            $null = Get-ChildPath $backup $relative
            if ($item.PSIsContainer) {
                if (-not $directories.Contains($relative)) { throw 'Unknown backup folder.' }
                $queue.Push($item.FullName)
            } else {
                if (-not $expected.Remove($relative) -or $item.Length -gt 16777216) { throw 'Unknown backup content.' }
                $files.Add($item.FullName)
            }
        }
    }
    if ($expected.Count) { throw 'Incomplete backup.' }
    return [pscustomobject]@{path=$backup; files=$files; folders=$folders}
}

function Remove-OldAddonBackups([string]$Game) {
    try {
        if ((Get-Item -LiteralPath $Game -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { return }
        $root = Get-ChildPath $Game 'Addons/Backups'
        if (-not (Test-Path -LiteralPath $root -PathType Container)) { return }
        $entries = @(Get-ChildItem -LiteralPath $root -Force | Select-Object -First 1025)
        if ($entries.Count -gt 1024) { return }
        $candidates = [Collections.Generic.List[object]]::new()
        foreach ($entry in ($entries | Sort-Object Name -Descending)) {
            try { $candidates.Add((Get-CompletedAddonBackup $Game $entry.Name)) } catch { }
        }
        $kept = 0
        $failed = $false
        foreach ($candidate in $candidates) {
            if ($candidate.files.Count -gt 1) { $kept++; if ($kept -le 3) { continue } }
            try {
                $candidate = Get-CompletedAddonBackup $Game ([IO.Path]::GetFileName($candidate.path))
                foreach ($file in ($candidate.files | Sort-Object { [IO.Path]::GetFileName($_) -eq 'installation.json' })) {
                    $relative = $file.Substring($Game.TrimEnd('\').Length+1)
                    $checked = Get-ChildPath $Game $relative
                    if (-not $checked.StartsWith($root+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Backup is outside its folder.' }
                    [IO.File]::Delete($checked)
                }
                for ($i=$candidate.folders.Count-1; $i -ge 0; $i--) {
                    $checked = Get-ChildPath $Game ($candidate.folders[$i].Substring($Game.TrimEnd('\').Length+1))
                    if (-not $checked.StartsWith($root+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Backup is outside its folder.' }
                    [IO.Directory]::Delete($checked,$false)
                }
            } catch { $failed = $true }
        }
        if ($failed) { Write-Warning 'Some older addon backups could not be removed.' }
    } catch { }
}

function Get-AddonSelection([string]$Game) {
    $path = Get-ChildPath $Game 'Addons/Runtime/selection.json'
    if (-not (Test-Path -LiteralPath $path)) { return $null }
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw 'Invalid addon selection.' }
    if ((Get-Item -LiteralPath $path).Length -gt 8192) { throw 'Invalid addon selection.' }
    $selected = [IO.File]::ReadAllText($path) | ConvertFrom-Json
    if ($selected.schema -ne 1 -or $selected.definitions -isnot [array] -or $selected.definitions.Count -gt 64) { throw 'Invalid addon selection.' }
    $paths = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($name in $selected.definitions) {
        if ($name -isnot [string] -or $name -cnotmatch '^Addons/[A-Za-z0-9_-]+/addon\.ini$' -or -not $paths.Add($name)) { throw 'Invalid addon selection.' }
    }
    return ,$paths
}

function Assert-GraphicsReady([string]$Game) {
    if (Test-Path -LiteralPath (Get-ChildPath $Game '.dr-client/graphics-transaction.json')) { throw 'Open the launcher and select Repair to finish the interrupted graphics change.' }
}

function Test-AddonTransactionPath([string]$Path) {
    $Path -cin @('d3d9.dll','d3d9.previous.dll','Addons/Runtime/Addons.dll','Addons/Runtime/ui.bin',
        'Addons/Runtime/ui-resources.json','Addons/Runtime/selection.json','Addons/Update.cmd','Addons/Runtime/Update.ps1',
        'Addons/Update.sh','Addons/Update.command','Addons/Runtime/macOS.py') -or
        $Path -cmatch '^Addons/(?:Licenses/[A-Za-z0-9_-]+\.txt|[A-Za-z0-9_-]+/addon(?:\.saved)?\.ini)$'
}

function Get-AddonFileHash([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return $null }
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf) -or (Get-Item -LiteralPath $Path).Length -gt 33554432) {
        throw 'An addon file is not a regular file of the expected size.'
    }
    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Write-AddonTransactionFile([string]$Path,[byte[]]$Bytes) {
    $parent = [IO.Path]::GetDirectoryName($Path)
    $null = [IO.Directory]::CreateDirectory($parent)
    $stage = Join-Path $parent ('addon-write-'+[Guid]::NewGuid().ToString('N')+'.tmp')
    try {
        $stream = [IO.File]::Open($stage,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
        try { $stream.Write($Bytes,0,$Bytes.Length); $stream.Flush($true) }
        finally { $stream.Dispose() }
        if ([IO.File]::Exists($Path)) { [IO.File]::Replace($stage,$Path,[NullString]::Value) }
        else { [IO.File]::Move($stage,$Path) }
    } finally { if ([IO.File]::Exists($stage)) { [IO.File]::Delete($stage) } }
}

function Save-AddonJournal([string]$Path,$Journal) {
    $bytes = [Text.Encoding]::UTF8.GetBytes(($Journal | ConvertTo-Json -Depth 5 -Compress))
    Write-AddonTransactionFile $Path $bytes
}

function Restore-AddonTransaction([string]$Game) {
    $path = Get-ChildPath $Game '.dr-client/android-addon-install.json'
    if (-not (Test-Path -LiteralPath $path)) { return }
    $file = Get-Item -LiteralPath $path
    if ($file.PSIsContainer -or $file.Length -gt 131072) { throw 'Invalid addon recovery journal.' }
    $journal = [IO.File]::ReadAllText($path) | ConvertFrom-Json
    if ($journal.id -cnotmatch '^[0-9a-fA-F]{32}$' -or $journal.committed -isnot [bool] -or @($journal.files).Count -notin (1..160)) {
        throw 'Invalid addon recovery journal.'
    }
    $backup = Get-ChildPath $Game ('.dr-client/android-addon-backups/'+$journal.id)
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($entry in $journal.files) {
        if (-not (Test-AddonTransactionPath $entry.path) -or -not $seen.Add($entry.path) -or
            ($null -ne $entry.before -and $entry.before -cnotmatch '^[0-9a-f]{64}$') -or
            ($null -ne $entry.after -and $entry.after -cnotmatch '^[0-9a-f]{64}$') -or
            ($null -eq $entry.after -and ($null -eq $entry.before -or
                ($entry.path -cne 'Addons/Runtime/selection.json' -and $entry.path -cnotmatch '/addon\.ini$')))) {
            throw 'Invalid addon recovery file.'
        }
        if ($journal.committed) { continue }
        $current = Get-AddonFileHash (Get-ChildPath $Game $entry.path)
        if ($current -cne $entry.before -and $current -cne $entry.after) { throw 'An addon changed during recovery. Files and backups were preserved.' }
        if ($null -ne $entry.before -and (Get-AddonFileHash (Get-ChildPath $backup $entry.path)) -cne $entry.before) {
            throw 'An addon recovery backup could not be verified.'
        }
    }
    if (-not $journal.committed) {
        for ($i=$journal.files.Count-1;$i -ge 0;$i--) {
            $entry = $journal.files[$i]
            $target = Get-ChildPath $Game $entry.path
            $current = Get-AddonFileHash $target
            if ($current -ceq $entry.before) { continue }
            if ($current -cne $entry.after) { throw 'An addon changed during recovery. Files and backups were preserved.' }
            if ($null -eq $entry.before) { [IO.File]::Delete($target) }
            else {
                $original = [IO.File]::ReadAllBytes((Get-ChildPath $backup $entry.path))
                if ((Get-BytesHash $original) -cne $entry.before) { throw 'An addon recovery backup changed.' }
                Write-AddonTransactionFile $target $original
            }
        }
    }
    $null = [IO.Directory]::CreateDirectory($backup)
    $receipt = if ($journal.committed) { 'installed.json' } else { 'restored.json' }
    [IO.File]::Move($path,(Get-ChildPath $backup $receipt))
}

function Install-Addons([string]$Game,[string]$Package) {
    $Game = [IO.Path]::GetFullPath($Game)
    $exe = Get-ChildPath $Game 'DungeonRunners.exe'
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'Choose the folder containing DungeonRunners.exe.' }
    $work = Get-ChildPath $Game '.dr-client'
    $owner = Get-ChildPath $work 'owner'
    if ([IO.Directory]::Exists($work) -and -not [IO.File]::Exists($owner) -and @(Get-ChildItem -LiteralPath $work -Force).Count) {
        throw 'The launcher data folder has an unknown owner.'
    }
    $null = [IO.Directory]::CreateDirectory($work)
    $gameLock = $null
    $scriptLock = $null
    try {
        $launcherStaging = ([IO.Path]::GetDirectoryName($PSScriptRoot) -ieq $work) -and
            ([IO.Path]::GetFileName($PSScriptRoot) -cmatch '^addons-[0-9a-f]{32}$')
        if (-not $launcherStaging) {
            try { $gameLock = [IO.File]::Open((Get-ChildPath $work 'update.lock'),'OpenOrCreate','ReadWrite','None') }
            catch { throw 'Another launcher operation is running. Try again after it completes.' }
        }
        if (-not [IO.File]::Exists($owner)) { Write-AddonTransactionFile $owner ([Text.Encoding]::ASCII.GetBytes('Dungeon-Runners-Launcher:1')) }
        if ([IO.File]::ReadAllText($owner) -cne 'Dungeon-Runners-Launcher:1') { throw 'The launcher data folder has an unknown owner.' }
        $scriptLock = [IO.File]::Open((Get-ChildPath $work 'addon-script.lock'),'OpenOrCreate','ReadWrite','None')
        if (Get-Process -Name DungeonRunners,DungeonRunners118 -ErrorAction SilentlyContinue) { throw 'Close Dungeon Runners before installing or updating addons.' }
        if ((Test-Path -LiteralPath (Get-ChildPath $work 'transaction')) -or (Test-Path -LiteralPath (Get-ChildPath $work 'addon-removal.json'))) {
            throw 'Open the launcher and select Repair to finish the interrupted operation.'
        }
        Assert-GraphicsReady $Game
        Restore-AddonTransaction $Game
        Install-AddonsLocked $Game $Package
    } finally {
        if ($scriptLock) { $scriptLock.Dispose() }
        if ($gameLock) { $gameLock.Dispose() }
    }
}

function Install-AddonsLocked([string]$Game,[string]$Package) {
    $Game = [IO.Path]::GetFullPath($Game)
    $Package = [IO.Path]::GetFullPath($Package)
    Assert-GraphicsReady $Game
    if (Get-Process -Name DungeonRunners,DungeonRunners118 -ErrorAction SilentlyContinue) { throw 'Close Dungeon Runners before installing or updating addons.' }
    $manifest = Get-Content -LiteralPath (Join-Path $Package 'package.json') -Raw | ConvertFrom-Json
    if ($manifest.schema -ne 1 -or @($manifest.files).Count -lt 4 -or @($manifest.files).Count -gt 64) { throw 'Invalid release package.' }
    $exe = Get-ChildPath $Game 'DungeonRunners.exe'
    if (-not (Test-Path -LiteralPath $exe)) { throw 'Choose the folder containing DungeonRunners.exe.' }
    $clientHash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($manifest.PSObject.Properties.Name -contains 'clientCompatibility') {
        if (-not (Test-ClientCompatibility $exe $manifest.clientCompatibility)) { throw 'Required client code conflicts with these addons. No files were changed. Open the launcher and select Addons to resolve the conflict.' }
    } elseif ($clientHash -notin $manifest.clients) { throw 'This client version is not supported. No files were changed.' }
    $licenseRelatives = @(Get-AddonLicensePaths)
    foreach ($relative in $licenseRelatives) {
        $licensePath = Get-ChildPath $Game $relative
        if ((Test-Path -LiteralPath $licensePath) -and -not (Test-Path -LiteralPath $licensePath -PathType Leaf)) { throw 'The addon license target is a directory.' }
    }
    $paths = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($file in $manifest.files) {
        if ($file.path -in $licenseRelatives) { throw 'The addon licenses are managed separately from package files.' }
        if (-not (Test-AddonTransactionPath $file.path) -or $file.path -cin @('d3d9.previous.dll','Addons/Runtime/selection.json','Addons/Runtime/ui.bin') -or $file.path -cmatch '/addon\.saved\.ini$') { throw 'The package contains an unsupported installation target.' }
        if (-not $paths.Add($file.path)) { throw 'Duplicate package file.' }
        $source = Get-ChildPath $Package $file.path
        $null = Get-ChildPath $Game $file.path
        if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash.ToLowerInvariant() -ne $file.sha256) { throw ('Damaged release package: '+$file.path) }
    }
    foreach ($required in @('d3d9.dll','Addons/Runtime/Addons.dll','Addons/Runtime/ui-resources.json','Addons/DamageMeter/addon.ini','Addons/HideGoldLabels/addon.ini','Addons/Update.cmd','Addons/Runtime/Update.ps1')) {
        if (-not $paths.Contains($required)) { throw ('Missing release file: '+$required) }
    }
    $loader = Get-ChildPath $Game 'd3d9.dll'
    $preserved = Get-ChildPath $Game 'd3d9.previous.dll'
    $chainLoaders = @($manifest.chainLoaders | Where-Object { $_ })
    if ($chainLoaders.Count -gt 64 -or @($chainLoaders | Where-Object { $_ -notmatch '^[a-f0-9]{64}$' }).Count) { throw 'Invalid graphics compatibility list.' }
    $localFiles = @{}
    $loaderHash = if (Test-Path -LiteralPath $loader) { (Get-FileHash -LiteralPath $loader).Hash.ToLowerInvariant() } else { '' }
    if ($loaderHash -in $chainLoaders) {
        if ((Get-Item -LiteralPath $loader).Length -gt 16777216) { throw 'The existing d3d9.dll is too large.' }
        $localFiles['d3d9.previous.dll'] = [IO.File]::ReadAllBytes($loader)
        if ((Get-BytesHash $localFiles['d3d9.previous.dll']) -ne $loaderHash) { throw 'The existing d3d9.dll changed during installation.' }
    } elseif ($loaderHash -and $loaderHash -notin $manifest.loaders) {
        throw 'This d3d9.dll is not supported for coexistence. It was left untouched.'
    }
    if (Test-Path -LiteralPath $preserved) {
        $preservedHash = (Get-FileHash -LiteralPath $preserved).Hash.ToLowerInvariant()
        if ($preservedHash -notin $chainLoaders -or ($localFiles.ContainsKey('d3d9.previous.dll') -and $preservedHash -ne $loaderHash)) { throw 'A different d3d9.previous.dll already exists. Both libraries were left untouched.' }
    }
    $metadata = Get-Content -LiteralPath (Join-Path $Package 'Addons\Runtime\ui-resources.json') -Raw | ConvertFrom-Json
    $ui = New-LocalUiCache $Game $metadata
    $localFiles['Addons/Runtime/ui.bin'] = $ui
    foreach ($relative in $licenseRelatives) {
        if (-not (Test-Path -LiteralPath (Get-ChildPath $Game $relative))) { $localFiles[$relative] = Get-AddonLicenseBytes }
    }
    $identity = [Guid]::NewGuid().ToString('N')
    $backupRoot = Get-ChildPath $Game ('.dr-client/android-addon-backups/'+$identity)
    $pendingRoot = Get-ChildPath $Game ('Addons/Runtime/.install-'+$identity)
    $files = @($manifest.files | Where-Object path -ne 'd3d9.dll') + @($localFiles.Keys | ForEach-Object { [pscustomobject]@{path=$_; sha256=(Get-BytesHash $localFiles[$_])} }) + @($manifest.files | Where-Object path -eq 'd3d9.dll')
    $selection = Get-AddonSelection $Game
    if ($null -ne $selection) { $files = @($files | Where-Object { -not $_.path.EndsWith('/addon.ini') -or $selection.Contains($_.path) }) }
    $files = @($files | Where-Object { -not ($_.path.EndsWith('/addon.ini') -and (Test-Path -LiteralPath (Get-ChildPath $Game $_.path) -PathType Leaf)) })
    $needed = @($files | Where-Object {
        $destination = Get-ChildPath $Game $_.path
        -not (Test-Path -LiteralPath $destination) -or (Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash.ToLowerInvariant() -ne $_.sha256
    })
    if (-not $needed.Count) {
        Assert-GraphicsReady $Game
        return ('Version V'+$manifest.version+' is already installed.')
    }
    Assert-GraphicsReady $Game
    $journalPath = Get-ChildPath $Game '.dr-client/android-addon-install.json'
    $entries = [Collections.Generic.List[object]]::new()
    try {
        foreach ($file in $needed) {
            $destination = Get-ChildPath $Game $file.path
            $before = Get-AddonFileHash $destination
            if ($null -ne $before -and ($file.path -in $licenseRelatives -or $file.path.EndsWith('/addon.ini'))) { continue }
            if ($before -ceq $file.sha256) { continue }
            $pending = Get-ChildPath $pendingRoot $file.path
            $source = if ($localFiles.ContainsKey($file.path)) { $localFiles[$file.path] } else { [IO.File]::ReadAllBytes((Get-ChildPath $Package $file.path)) }
            if ((Get-BytesHash $source) -cne $file.sha256) { throw 'An installation file changed while being staged.' }
            Write-AddonTransactionFile $pending $source
            if ($null -ne $before) {
                $original = [IO.File]::ReadAllBytes($destination)
                if ((Get-BytesHash $original) -cne $before) { throw 'An addon file changed while being backed up.' }
                Write-AddonTransactionFile (Get-ChildPath $backupRoot $file.path) $original
            }
            $entries.Add([pscustomobject]@{path=$file.path; before=$before; after=$file.sha256})
        }
        if (-not $entries.Count) { return ('Version V'+$manifest.version+' is already installed.') }
        foreach ($entry in $entries) {
            if ((Get-AddonFileHash (Get-ChildPath $Game $entry.path)) -cne $entry.before) { throw 'An addon file changed before installation.' }
        }
        if ((Get-AddonFileHash $loader) -cne $(if ($loaderHash) { $loaderHash } else { $null })) { throw 'The graphics library changed before installation.' }
        $journal = [pscustomobject]@{id=$identity; committed=$false; files=$entries.ToArray()}
        Save-AddonJournal $journalPath $journal
        foreach ($entry in $entries) {
            if (Get-Process -Name DungeonRunners,DungeonRunners118 -ErrorAction SilentlyContinue) { throw 'Close Dungeon Runners before installing or updating addons.' }
            $destination = Get-ChildPath $Game $entry.path
            if ((Get-AddonFileHash $destination) -cne $entry.before) { throw 'An addon file changed during installation.' }
            $bytes = [IO.File]::ReadAllBytes((Get-ChildPath $pendingRoot $entry.path))
            if ((Get-BytesHash $bytes) -cne $entry.after) { throw 'An installation file changed while being staged.' }
            Write-AddonTransactionFile $destination $bytes
        }
        foreach ($entry in $entries) {
            if ((Get-AddonFileHash (Get-ChildPath $Game $entry.path)) -cne $entry.after) { throw 'Installed file verification failed.' }
        }
        $journal.committed = $true
        Save-AddonJournal $journalPath $journal
        Restore-AddonTransaction $Game
    } catch {
        $failure = $_
        Restore-AddonTransaction $Game
        throw $failure
    } finally {
        if (Test-Path -LiteralPath $pendingRoot) {
            $resolved = (Resolve-Path -LiteralPath $pendingRoot).Path
            $allowed = [IO.Path]::GetFullPath((Join-Path $Game 'Addons\Runtime')).TrimEnd('\')+'\'
            if ($resolved -eq $pendingRoot -and $resolved.StartsWith($allowed,[StringComparison]::OrdinalIgnoreCase)) {
                Remove-Item -LiteralPath $resolved -Recurse -Force -ErrorAction SilentlyContinue
            }
        }
    }
    return ('Installed V'+$manifest.version+'. Start the game normally, then open ESC > Addons. Existing settings and history were preserved.')
}

if ($MyInvocation.InvocationName -eq '.') { return }
try {
    if (-not $ClientDirectory) { $ClientDirectory = Get-RememberedGameFolder }
    if ($Interactive -and (-not $ClientDirectory -or -not (Test-Path -LiteralPath (Join-Path $ClientDirectory 'DungeonRunners.exe') -PathType Leaf))) {
        Add-Type -AssemblyName System.Windows.Forms
        $picker = New-Object System.Windows.Forms.FolderBrowserDialog
        $picker.Description = 'Game folder not found. Select the folder containing DungeonRunners.exe.'
        $picker.ShowNewFolderButton = $false
        if ($ClientDirectory) { $picker.SelectedPath = $ClientDirectory }
        if ($picker.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { exit 0 }
        $ClientDirectory = $picker.SelectedPath
        $picker.Dispose()
    }
    if (-not $ClientDirectory) { throw 'Use Install.cmd or provide -ClientDirectory.' }
    $result = Install-Addons $ClientDirectory $PSScriptRoot
    Save-GameFolder $ClientDirectory
    Write-Output $result
    if ($Interactive) { Add-Type -AssemblyName System.Windows.Forms; $null = [System.Windows.Forms.MessageBox]::Show($result,'Dungeon Runners Addons','OK','Information') }
} catch {
    if ($Interactive) { Add-Type -AssemblyName System.Windows.Forms; $null = [System.Windows.Forms.MessageBox]::Show($_.Exception.Message,'Installation stopped','OK','Error') }
    Write-Error $_
    exit 1
}
