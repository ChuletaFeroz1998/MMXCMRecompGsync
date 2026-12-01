# First-run worker launched in the setup job with stdout and stderr in setup.log.
# Cache the verified ZIP. Each build gets its own isolated interpreter and import paths.
$ErrorActionPreference = 'Stop'
# A parent PowerShell 7 process may pass a module path without the Windows PowerShell modules.
$env:PSModulePath = "$PSHOME\Modules;$env:PSModulePath"
$ProgressPreference = 'SilentlyContinue'
$version = '3.14.8'
$name = "python-$version-embed-amd64.zip"
$digest = 'a93abe456ab01bd96d7a085b3cdb6566b3063f4241360d114142fbdb07f0a310'
$cache = $env:MMXCM_TOOL_CACHE
if (!$cache) { $cache = Join-Path $env:LOCALAPPDATA 'Command Mission Recomp\Tools' }
$cache = [IO.Path]::GetFullPath($cache)
$archive = Join-Path $cache $name
$stage = Join-Path $cache ('python-' + [Guid]::NewGuid().ToString('N'))
$result = 1
try {
    [void][IO.Directory]::CreateDirectory($stage)
    $lock = [IO.File]::Open((Join-Path $cache 'python.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
    try {
        if (!(Test-Path -LiteralPath $archive -PathType Leaf) -or
            (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $digest) {
            $download = Join-Path $stage $name
            if ($env:MMXCM_TOOL_ARCHIVES) {
                [IO.File]::Copy((Join-Path $env:MMXCM_TOOL_ARCHIVES $name), $download)
            } else {
                Write-Output "Downloading the private Python $version runtime from python.org"
                [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
                Invoke-WebRequest -UseBasicParsing -Uri "https://www.python.org/ftp/python/$version/$name" -OutFile $download -TimeoutSec 120
            }
            if ((Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash -ne $digest) {
                throw "SHA-256 mismatch for $name. Retry setup with a fresh copy."
            }
            [IO.File]::Copy($download, $archive, $true)
        }
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $runtime = Join-Path $stage 'runtime'
        [IO.Compression.ZipFile]::ExtractToDirectory($archive, $runtime)
    } finally {
        $lock.Dispose()
    }

    # Embedded Python ignores PATH, PYTHONPATH and the current directory. Its
    # subprocesses also need the matching source tree when running wiikit.recomp.
    $port = Join-Path (Split-Path -Parent $PSScriptRoot) 'src'
    $utf8 = [Text.UTF8Encoding]::new($false)
    [IO.File]::AppendAllText((Join-Path $runtime 'python314._pth'), "`n$PSScriptRoot`n$port`n", $utf8)
    [Console]::OutputEncoding = $utf8
    & (Join-Path $runtime 'python.exe') -X utf8 -B -u (Join-Path $PSScriptRoot 'build_windows.py') @args
    $result = $LASTEXITCODE
} catch {
    [Console]::Error.WriteLine("Windows setup: " + $_.Exception.Message)
} finally {
    if ((Test-Path -LiteralPath $stage) -and
        [IO.Path]::GetDirectoryName((Resolve-Path -LiteralPath $stage).ProviderPath) -eq $cache) {
        Remove-Item -LiteralPath $stage -Recurse -Force
    }
}
exit $result
