param([Parameter(Mandatory)][string]$PackRoot)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
$PackRoot = [IO.Path]::GetFullPath($PackRoot)
$installed = Join-Path $PackRoot 'Installed'
$orderFile = Join-Path $PackRoot 'packs.txt'
$exportFlag = Join-Path $PackRoot 'export.enabled'
$utf8 = [Text.UTF8Encoding]::new($false, $true)
$pngName = '^gx-\d{1,4}x\d{1,4}-f\d{1,2}-m\d{1,2}-[0-9a-f]{16}-[0-9a-f]{16}(\.mip[1-9]\d?)?\.png$'
[void][IO.Directory]::CreateDirectory($installed)

function Read-Pack([string]$Manifest) {
    if (([IO.FileInfo]$Manifest).Length -gt 8192) { throw 'The texture pack manifest is too large.' }
    $lines = [IO.File]::ReadAllLines($Manifest, $utf8)
    if ($lines[0] -cne 'MMXCM-texture-pack-v1') { throw 'The file is not a Command Mission texture pack manifest.' }
    $id = ''; $name = ''
    foreach ($line in $lines) {
        if ($line.StartsWith('id=')) { $id = $line.Substring(3) }
        if ($line.StartsWith('name=')) { $name = $line.Substring(5).Trim() }
    }
    if ($id -cnotmatch '^[a-z0-9_-]{1,64}$' -or $id -match '^(con|prn|aux|nul|com[0-9]|lpt[0-9])$' -or
        $name.Length -lt 1 -or $name.Length -gt 100 -or $name -match '[\x00-\x1f]') { throw 'The pack needs a valid id and display name.' }
    [PSCustomObject]@{ Id=$id; Name=$name; Enabled=$true }
}
function Write-Order {
    $lines = [Collections.Generic.List[string]]::new()
    $lines.Add('MMXCM-texture-packs-v1')
    foreach ($pack in $packs) { $lines.Add(('{0}{1}{2}' -f [int]$pack.Enabled, [char]9, $pack.Id)) }
    $tmp = Join-Path $PackRoot ([Guid]::NewGuid().ToString('N') + '.tmp')
    $backup = "$tmp.old"
    try {
        [IO.File]::WriteAllLines($tmp, $lines.ToArray(), $utf8)
        if ([IO.File]::Exists($orderFile)) { [IO.File]::Replace($tmp, $orderFile, $backup) }
        else { [IO.File]::Move($tmp, $orderFile) }
    } finally { [IO.File]::Delete($tmp); [IO.File]::Delete($backup) }
}
function Install-Pack([string]$SourceFile) {
    $stage = Join-Path $PackRoot ('install-' + [Guid]::NewGuid().ToString('N'))
    [void][IO.Directory]::CreateDirectory($stage)
    $zip = $null
    try {
        $entries = [Collections.Generic.List[object]]::new()
        if ([IO.Path]::GetExtension($SourceFile) -eq '.zip') {
            $zip = [IO.Compression.ZipFile]::OpenRead($SourceFile)
            $manifests = @($zip.Entries | Where-Object { $_.Name -ceq 'pack.ini' })
            if ($manifests.Count -ne 1) { throw 'A ZIP must contain exactly one pack.ini.' }
            $prefix = $manifests[0].FullName.Substring(0, $manifests[0].FullName.Length - 8)
            foreach ($entry in $zip.Entries) {
                if ($entry.FullName -ceq ($prefix + $entry.Name)) { $entries.Add($entry) }
            }
        } else {
            if ([IO.Path]::GetFileName($SourceFile) -cne 'pack.ini') { throw 'Choose pack.ini or a texture pack ZIP.' }
            foreach ($file in [IO.DirectoryInfo]::new([IO.Path]::GetDirectoryName($SourceFile)).GetFiles()) {
                if (($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -eq 0) { $entries.Add($file) }
            }
        }
        $bytes = [long]0
        $count = 0
        $buffer = [byte[]]::new(65536)
        foreach ($entry in $entries) {
            if ($entry.Name -cne 'pack.ini' -and $entry.Name -cnotmatch $pngName) { continue }
            $bytes += $entry.Length
            if ($entry.Length -gt 134217728 -or $bytes -gt 1073741824 -or ++$count -gt 8192) { throw 'The pack exceeds the supported image budget.' }
            $inputStream = if ($zip) { $entry.Open() } else { $entry.OpenRead() }
            try {
                $dest = [IO.File]::Open((Join-Path $stage $entry.Name), 'CreateNew', 'Write', 'None')
                try {
                    while (($read=$inputStream.Read($buffer,0,$buffer.Length)) -gt 0) {
                        if ($dest.Length+$read -gt $entry.Length) { throw 'Invalid pack entry length.' }
                        $dest.Write($buffer,0,$read)
                    }
                    if ($dest.Length -ne $entry.Length) { throw 'Incomplete pack entry.' }
                }
                finally { $dest.Dispose() }
            } finally { $inputStream.Dispose() }
        }
        if (-not @(Get-ChildItem -LiteralPath $stage -File | Where-Object { $_.Name -cmatch $pngName -and $_.Name -notmatch '\.mip\d+\.png$' }).Count) {
            throw 'The pack has no base PNG images named with a GameCube texture identifier.'
        }
        $pack = Read-Pack (Join-Path $stage 'pack.ini')
        $destination = Join-Path $installed $pack.Id
        if ([IO.Directory]::Exists($destination)) { throw "A pack with the id '$($pack.Id)' is already installed." }
        [IO.Directory]::Move($stage, $destination)
        return $pack
    } finally {
        if ($zip) { $zip.Dispose() }
        if ([IO.Directory]::Exists($stage) -and [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($stage)) -eq $PackRoot) {
            [IO.Directory]::Delete($stage, $true)
        }
    }
}

function Show-PackManager {
    $packs = [Collections.Generic.List[object]]::new()
    $known = @{}
    if ([IO.File]::Exists($orderFile)) {
        foreach ($line in [IO.File]::ReadAllLines($orderFile,$utf8)) {
            if ($line -cmatch '^([01])\t([a-z0-9_-]{1,64})$') {
                $id=$Matches[2];$enabled=$Matches[1] -eq '1'
                $manifest=Join-Path $installed "$id/pack.ini"
                if (-not $known.ContainsKey($id) -and [IO.File]::Exists($manifest)) {
                    $pack=Read-Pack $manifest;$pack.Enabled=$enabled;$packs.Add($pack);$known[$id]=$true
                }
            }
        }
    }
    foreach ($folder in [IO.DirectoryInfo]::new($installed).GetDirectories()) {
        if ($known.ContainsKey($folder.Name) -or $folder.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
        $manifest=Join-Path $folder.FullName 'pack.ini'
        if (![IO.File]::Exists($manifest)) { continue }
        $pack=Read-Pack $manifest
        if ($pack.Id -ceq $folder.Name) { $pack.Enabled=$false;$packs.Add($pack) }
    }
    [Windows.Forms.Application]::EnableVisualStyles()
    $form=[Windows.Forms.Form]::new();$form.Text='Texture packs';$form.StartPosition='CenterScreen'
    $form.ClientSize=[Drawing.Size]::new(522,345);$form.FormBorderStyle='FixedDialog';$form.MaximizeBox=$false
    $label=[Windows.Forms.Label]::new();$label.Text='Enabled packs take effect on the next Play. Higher packs have priority.';$label.SetBounds(14,14,495,22);$form.Controls.Add($label)
    $list=[Windows.Forms.CheckedListBox]::new();$list.SetBounds(14,42,358,208);$list.CheckOnClick=$true;$form.Controls.Add($list)
    $state=@{ Loading=$false }
    function Refresh-List([int]$Selection) {
        $state.Loading=$true
        try {
            $list.Items.Clear()
            foreach ($pack in $packs) { [void]$list.Items.Add($pack.Name,[bool]$pack.Enabled) }
            if ($Selection -ge 0 -and $Selection -lt $packs.Count) { $list.SelectedIndex=$Selection }
        } finally { $state.Loading=$false }
    }
    function Button([string]$Text,[int]$X,[int]$Y,[scriptblock]$Action) {
        $button=[Windows.Forms.Button]::new();$button.Text=$Text;$button.SetBounds($X,$Y,121,29)
        $button.Add_Click($Action);$form.Controls.Add($button)
    }
    function Move-Pack([int]$Step) {
        $i=$list.SelectedIndex;$j=$i+$Step
        if ($i -lt 0 -or $j -lt 0 -or $j -ge $packs.Count) { return }
        $pack=$packs[$i];$packs.RemoveAt($i);$packs.Insert($j,$pack)
        Write-Order;Refresh-List $j
    }
    $list.Add_ItemCheck({param($sender,$event)
        if (!$state.Loading) { $packs[$event.Index].Enabled=$event.NewValue -eq [Windows.Forms.CheckState]::Checked; Write-Order }
    })
    Button 'Install pack...' 387 42 {
        $picker=[Windows.Forms.OpenFileDialog]::new();$picker.Filter='Texture packs (*.zip, pack.ini)|*.zip;pack.ini';$picker.RestoreDirectory=$true
        try { if ($picker.ShowDialog($form) -eq 'OK') {
            $pack=Install-Pack $picker.FileName;$packs.Insert(0,$pack);Write-Order;Refresh-List 0
        } } catch { [void][Windows.Forms.MessageBox]::Show($form,$_.Exception.Message,'Texture packs') }
        finally { $picker.Dispose() }
    }
    Button 'Move up' 387 82 { Move-Pack -1 }
    Button 'Move down' 387 122 { Move-Pack 1 }
    $export=[Windows.Forms.CheckBox]::new();$export.Text='Export original textures for pack creation';$export.SetBounds(14,256,380,27)
    $export.Checked=[IO.File]::Exists($exportFlag)
    $export.Add_CheckedChanged({ if ($export.Checked) { [IO.File]::WriteAllText($exportFlag,'') } else { [IO.File]::Delete($exportFlag) } })
    $form.Controls.Add($export)
    Button 'Done' 387 301 { $form.Close() }
    Refresh-List -1
    try { [void]$form.ShowDialog() } finally { $form.Dispose() }
}
$lock = $null
try {
    $lock=[IO.File]::Open((Join-Path $PackRoot 'manager.lock'),'OpenOrCreate','ReadWrite','None')
    Show-PackManager
} catch { [void][Windows.Forms.MessageBox]::Show($_.Exception.Message,'Texture packs') }
finally { if ($lock) { $lock.Dispose() } }
