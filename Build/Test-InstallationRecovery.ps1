param([Parameter(Mandatory)][string]$TemporaryParent)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../Install.ps1')
$parent = (Resolve-Path -LiteralPath $TemporaryParent).ProviderPath
$game = Get-ChildPath $parent ('addon-recovery-'+[Guid]::NewGuid().ToString('N'))
$null = [IO.Directory]::CreateDirectory($game)
$path = 'Addons/Runtime/Addons.dll'
$journalPath = Get-ChildPath $game '.dr-client/android-addon-install.json'
$target = Get-ChildPath $game $path
$old = [Text.Encoding]::ASCII.GetBytes('old runtime')
$new = [Text.Encoding]::ASCII.GetBytes('new runtime')

function Set-FixtureJournal([bool]$Committed) {
    $id = [Guid]::NewGuid().ToString('N')
    $backup = Get-ChildPath $game ('.dr-client/android-addon-backups/'+$id+'/'+$path)
    Write-AddonTransactionFile $backup $old
    Write-AddonTransactionFile $target $new
    Save-AddonJournal $journalPath ([pscustomobject]@{
        id=$id; committed=$Committed; files=@([pscustomobject]@{path=$path; before=(Get-BytesHash $old); after=(Get-BytesHash $new)})
    })
    [IO.Path]::GetDirectoryName([IO.Path]::GetDirectoryName([IO.Path]::GetDirectoryName($backup)))
}

$backupRoot = Set-FixtureJournal $false
Restore-AddonTransaction $game
if ((Get-AddonFileHash $target) -cne (Get-BytesHash $old) -or [IO.File]::Exists($journalPath) -or
    -not [IO.File]::Exists((Join-Path $backupRoot 'restored.json'))) { throw 'Interrupted addon installation did not roll back.' }

$backupRoot = Set-FixtureJournal $true
Restore-AddonTransaction $game
if ((Get-AddonFileHash $target) -cne (Get-BytesHash $new) -or [IO.File]::Exists($journalPath) -or
    -not [IO.File]::Exists((Join-Path $backupRoot 'installed.json'))) { throw 'Completed addon installation did not finalize.' }

$backupRoot = Set-FixtureJournal $false
$edited = [Text.Encoding]::ASCII.GetBytes('a local edit')
Write-AddonTransactionFile $target $edited
$rejected = $false
try { Restore-AddonTransaction $game }
catch { $rejected = $_.Exception.Message -like '*changed during recovery*' }
if (-not $rejected -or (Get-AddonFileHash $target) -cne (Get-BytesHash $edited) -or -not [IO.File]::Exists($journalPath)) {
    throw 'Recovery did not preserve modified addon files.'
}

Write-Output 'PASS addon journal rollback, commit and local-change protection.'
