param(
  [switch]$NoBrowser,
  [int]$Port = 47832
)

$ErrorActionPreference = 'Stop'

$RootDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$IndexPath = Join-Path $RootDir 'index.html'
$BackendPath = Join-Path $RootDir 'backend.exe'
$MainCppPath = Join-Path $RootDir 'main.cpp'
$HeaderPath = Join-Path $RootDir 'header.hpp'

if (-not (Test-Path -LiteralPath $IndexPath)) {
  Write-Error "index.html not found in $RootDir"
  exit 1
}

function Ensure-BackendCompiled {
  $needsBuild = -not (Test-Path -LiteralPath $BackendPath)
  if (-not $needsBuild) {
    $binTime = (Get-Item -LiteralPath $BackendPath).LastWriteTimeUtc
    if ((Test-Path -LiteralPath $MainCppPath) -and (Get-Item -LiteralPath $MainCppPath).LastWriteTimeUtc -gt $binTime) {
      $needsBuild = $true
    }
    if ((Test-Path -LiteralPath $HeaderPath) -and (Get-Item -LiteralPath $HeaderPath).LastWriteTimeUtc -gt $binTime) {
      $needsBuild = $true
    }
  }

  if (-not $needsBuild) {
    return @{ ok = $true; rebuilt = $false }
  }

  $compiler = Get-Command 'g++' -ErrorAction SilentlyContinue
  if (-not $compiler) {
    $fallback = 'D:\Mingw64\bin\g++.exe'
    if (Test-Path -LiteralPath $fallback) {
      $compiler = @{ Source = $fallback }
    }
  }
  if (-not $compiler) {
    return @{ ok = $false; error = 'g++ not found on PATH; cannot compile backend.exe' }
  }

  $out = & $compiler.Source '-O3' '-std=c++17' $MainCppPath '-o' $BackendPath 2>&1
  if ($LASTEXITCODE -ne 0) {
    return @{ ok = $false; error = "g++ failed: $($out -join ' ')" }
  }
  return @{ ok = $true; rebuilt = $true }
}

$buildResult = Ensure-BackendCompiled
if (-not $buildResult.ok) {
  Write-Error $buildResult.error
  exit 1
}

# Prefer consistent port so browser app window keeps cached identity; fallback to ephemeral if busy
try {
  $tcp = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, $Port)
  $tcp.Start()
  $tcp.Stop()
} catch {
  $tcp = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, 0)
  $tcp.Start()
  $Port = ($tcp.LocalEndpoint).Port
  $tcp.Stop()
}

$Prefix = "http://127.0.0.1:$Port/"
$Listener = [System.Net.HttpListener]::new()
$Listener.Prefixes.Add($Prefix)
$Listener.Start()

function Send-Response {
  param(
    [System.Net.HttpListenerResponse]$Response,
    [int]$StatusCode,
    [string]$ContentType,
    [byte[]]$Bytes
  )
  try {
    $Response.StatusCode = $StatusCode
    $Response.ContentType = $ContentType
    $Response.Headers['Cache-Control'] = 'no-store, no-cache, must-revalidate'
    $Response.ContentLength64 = $Bytes.Length
    $Response.OutputStream.Write($Bytes, 0, $Bytes.Length)
  } catch {
    # Client disconnected early
  } finally {
    try { $Response.OutputStream.Close() } catch {}
  }
}

function Send-JsonText {
  param(
    [System.Net.HttpListenerResponse]$Response,
    [int]$StatusCode,
    [string]$JsonText
  )
  $bytes = [System.Text.Encoding]::UTF8.GetBytes($JsonText)
  Send-Response -Response $Response -StatusCode $StatusCode -ContentType 'application/json; charset=utf-8' -Bytes $bytes
}

function Send-Json {
  param(
    [System.Net.HttpListenerResponse]$Response,
    [int]$StatusCode,
    [object]$Obj
  )
  $json = $Obj | ConvertTo-Json -Depth 10 -Compress
  Send-JsonText -Response $Response -StatusCode $StatusCode -JsonText $json
}

function Read-RequestJson {
  param([System.Net.HttpListenerRequest]$Request)
  $reader = New-Object System.IO.StreamReader($Request.InputStream, [System.Text.Encoding]::UTF8)
  $body = $reader.ReadToEnd()
  $reader.Close()
  if ([string]::IsNullOrWhiteSpace($body)) { return $null }
  return $body | ConvertFrom-Json
}

$script:BackendProc = $null

function Stop-Backend {
  if ($null -ne $script:BackendProc) {
    try {
      if (-not $script:BackendProc.HasExited) {
        try {
          $script:BackendProc.StandardInput.WriteLine('QUIT')
          $script:BackendProc.StandardInput.Flush()
        } catch {}
        if (-not $script:BackendProc.WaitForExit(500)) {
          $script:BackendProc.Kill()
          $script:BackendProc.WaitForExit(1000) | Out-Null
        }
      }
    } catch {}
    try { $script:BackendProc.Dispose() } catch {}
    $script:BackendProc = $null
  }
}

function Format-Invariant {
  param([double]$Val)
  return $Val.ToString([System.Globalization.CultureInfo]::InvariantCulture)
}

function Start-Backend {
  param($Params)
  Stop-Backend

  $coughMargin    = if ($null -ne $Params.coughMargin)    { [double]$Params.coughMargin }    else { 0.1 }
  $progressRate   = if ($null -ne $Params.progressRate)   { [double]$Params.progressRate }   else { 0.02 }
  $transferProb   = if ($null -ne $Params.transferProb)   { [double]$Params.transferProb }   else { 0.3 }
  $maskedRatio    = if ($null -ne $Params.maskedRatio)    { [double]$Params.maskedRatio }    else { 0.4 }
  $jumpProb       = if ($null -ne $Params.jumpProb)       { [double]$Params.jumpProb }       else { 0.002 }
  $mapSize        = if ($null -ne $Params.mapSize)        { [int]$Params.mapSize }           else { 600 }
  $populationSize = if ($null -ne $Params.populationSize) { [int]$Params.populationSize }    else { 3000 }
  $range          = if ($null -ne $Params.range)          { [int]$Params.range }             else { 4 }
  $corpseHandle      = if ($null -ne $Params.corpseHandle)      { if ($Params.corpseHandle) { 1 } else { 0 } } else { 1 }
  $airborne          = if ($null -ne $Params.airborne)          { if ($Params.airborne) { 1 } else { 0 } } else { 1 }
  $randomProgress    = if ($null -ne $Params.randomProgress)    { if ($Params.randomProgress) { 1 } else { 0 } } else { 1 }
  $maskEffectiveness = if ($null -ne $Params.maskEffectiveness) { [double]$Params.maskEffectiveness } else { 0.5 }
  $progressStdDev    = if ($null -ne $Params.progressStdDev)    { [double]$Params.progressStdDev }    else { 0.02 }

  $argList = @(
    (Format-Invariant $coughMargin),
    (Format-Invariant $progressRate),
    (Format-Invariant $transferProb),
    (Format-Invariant $maskedRatio),
    (Format-Invariant $jumpProb),
    $mapSize.ToString(),
    $populationSize.ToString(),
    $range.ToString(),
    $corpseHandle.ToString(),
    $airborne.ToString(),
    $randomProgress.ToString(),
    (Format-Invariant $maskEffectiveness),
    (Format-Invariant $progressStdDev)
  ) -join ' '

  $psi = New-Object System.Diagnostics.ProcessStartInfo
  $psi.FileName = $BackendPath
  $psi.Arguments = $argList
  $psi.WorkingDirectory = $RootDir
  $psi.RedirectStandardInput = $true
  $psi.RedirectStandardOutput = $true
  $psi.RedirectStandardError = $true
  $psi.UseShellExecute = $false
  $psi.CreateNoWindow = $true

  $script:BackendProc = [System.Diagnostics.Process]::Start($psi)
}

function Step-Backend {
  param([int]$Steps = 1)
  if ($null -eq $script:BackendProc -or $script:BackendProc.HasExited) {
    throw 'Simulation backend is not running'
  }
  $clamped = [Math]::Max(1, [Math]::Min(200, $Steps))
  $script:BackendProc.StandardInput.WriteLine("STEP $clamped")
  $script:BackendProc.StandardInput.Flush()
  $line = $script:BackendProc.StandardOutput.ReadLine()
  if ([string]::IsNullOrEmpty($line)) {
    throw 'Simulation backend closed unexpectedly'
  }
  return $line
}

function Launch-AppWindow {
  param([string]$Url)
  $appProfileDir = Join-Path $env:LocalAppData 'PlagueSimulatorApp'
  $candidates = @(
    "$env:ProgramFiles(x86)\Microsoft\Edge\Application\msedge.exe",
    "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe",
    "$env:LocalAppData\Microsoft\Edge\Application\msedge.exe",
    "$env:ProgramFiles\Google\Chrome\Application\chrome.exe",
    "$env:ProgramFiles(x86)\Google\Chrome\Application\chrome.exe",
    "$env:LocalAppData\Google\Chrome\Application\chrome.exe",
    "$env:ProgramFiles\BraveSoftware\Brave-Browser\Application\brave.exe",
    "$env:LocalAppData\BraveSoftware\Brave-Browser\Application\brave.exe"
  )

  foreach ($exe in $candidates) {
    if ($exe -and (Test-Path -LiteralPath $exe)) {
      $args = @(
        "--app=$Url",
        "--user-data-dir=$appProfileDir",
        "--no-first-run",
        "--no-default-browser-check",
        "--class=PlagueSimulator"
      )
      Start-Process -FilePath $exe -ArgumentList $args | Out-Null
      return
    }
  }

  Start-Process -FilePath $Url | Out-Null
}

if (-not $NoBrowser) {
  Launch-AppWindow -Url $Prefix
} else {
  Write-Output "READY $Prefix"
}

$lastSeen = [DateTime]::UtcNow
$hasConnected = $false
$shutdownDeadline = $null
$pendingTask = $Listener.GetContextAsync()

try {
  while ($Listener.IsListening) {
    if ($pendingTask.Wait(300)) {
      $ctx = $pendingTask.Result
      $pendingTask = $Listener.GetContextAsync()

      $req = $ctx.Request
      $resp = $ctx.Response
      $path = $req.Url.AbsolutePath

      $lastSeen = [DateTime]::UtcNow
      $hasConnected = $true

      if ($path -ne '/api/shutdown') {
        $shutdownDeadline = $null
      }

      if ($req.HttpMethod -eq 'GET' -and ($path -eq '/' -or $path -eq '/index.html')) {
        $htmlBytes = [System.IO.File]::ReadAllBytes($IndexPath)
        Send-Response -Response $resp -StatusCode 200 -ContentType 'text/html; charset=utf-8' -Bytes $htmlBytes
      }
      elseif ($req.HttpMethod -eq 'GET' -and $path -eq '/api/health') {
        Send-Json -Response $resp -StatusCode 200 -Obj @{
          ok = $true
          mode = 'local-app'
          backendReady = (Test-Path -LiteralPath $BackendPath)
          running = ($null -ne $script:BackendProc -and -not $script:BackendProc.HasExited)
        }
      }
      elseif ($req.HttpMethod -eq 'POST' -and $path -eq '/api/start') {
        try {
          $payload = Read-RequestJson -Request $req
          Start-Backend -Params $payload
          $frameJson = Step-Backend -Steps 1
          Send-JsonText -Response $resp -StatusCode 200 -JsonText $frameJson
        } catch {
          Send-Json -Response $resp -StatusCode 500 -Obj @{ ok = $false; error = $_.Exception.Message }
        }
      }
      elseif ($req.HttpMethod -eq 'POST' -and $path -eq '/api/step') {
        try {
          $payload = Read-RequestJson -Request $req
          $steps = if ($null -ne $payload -and $null -ne $payload.steps) { [int]$payload.steps } else { 1 }
          $frameJson = Step-Backend -Steps $steps
          Send-JsonText -Response $resp -StatusCode 200 -JsonText $frameJson
        } catch {
          Send-Json -Response $resp -StatusCode 500 -Obj @{ ok = $false; error = $_.Exception.Message }
        }
      }
      elseif ($req.HttpMethod -eq 'POST' -and $path -eq '/api/stop') {
        Stop-Backend
        Send-Json -Response $resp -StatusCode 200 -Obj @{ ok = $true }
      }
      elseif ($req.HttpMethod -eq 'POST' -and $path -eq '/api/ping') {
        Send-Json -Response $resp -StatusCode 200 -Obj @{ ok = $true }
      }
      elseif ($req.HttpMethod -eq 'POST' -and $path -eq '/api/shutdown') {
        Stop-Backend
        $shutdownDeadline = [DateTime]::UtcNow.AddSeconds(2.5)
        Send-Json -Response $resp -StatusCode 200 -Obj @{ ok = $true }
      }
      else {
        Send-Json -Response $resp -StatusCode 404 -Obj @{ error = 'Not Found' }
      }
    }

    $now = [DateTime]::UtcNow
    if ($null -ne $shutdownDeadline -and $now -ge $shutdownDeadline) {
      break
    }
    $idleLimit = if ($hasConnected) { 25 } else { 35 }
    if (($now - $lastSeen).TotalSeconds -ge $idleLimit) {
      break
    }
  }
} finally {
  Stop-Backend
  try { $Listener.Stop() } catch {}
  try { $Listener.Close() } catch {}
}
