<#
Signs a release of Lobby Tapes. Run it on your own PC, never on GitHub.

  powershell -ExecutionPolicy Bypass -File sign-release.ps1 new-key      once: makes the key
  powershell -ExecutionPolicy Bypass -File sign-release.ps1              every release: signs the newest one

The key is a file in your Documents, locked with a password you pick. Copy that file to a USB stick
too: without it nobody can be updated any more. Anyone with the file AND the password can put
programs on everybody's PC. Keep both to yourself, and don't type the password anywhere else.
#>
param([string]$What = "sign", [string]$KeyFile = "", [string]$List = "", [string]$Password = "")
$ErrorActionPreference = "Stop"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$repo = "YordalStun/Gamelayers"
$home_ = Join-Path ([Environment]::GetFolderPath("MyDocuments")) "Lobby Tapes signing key"
if (-not $KeyFile) { $KeyFile = Join-Path $home_ "release-key.json" }
$sha = [Security.Cryptography.HashAlgorithmName]::SHA256
$testing = [bool]$Password   # only the build's own test gives it here

function Random-Bytes([int]$n) {
  $b = New-Object byte[] $n
  $r = [Security.Cryptography.RandomNumberGenerator]::Create()
  $r.GetBytes($b); $r.Dispose()
  return ,$b
}

function Ask-Password([string]$text) {
  $p = [Runtime.InteropServices.Marshal]::SecureStringToBSTR((Read-Host $text -AsSecureString))
  try { return [Runtime.InteropServices.Marshal]::PtrToStringBSTR($p) } finally { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($p) }
}

# The password becomes 64 bytes: half locks the key, half notices a wrong password or a changed file.
function Lock-Keys([string]$pass, [byte[]]$salt, [int]$rounds) {
  $k = New-Object Security.Cryptography.Rfc2898DeriveBytes -ArgumentList $pass, $salt, $rounds, $sha
  $b = $k.GetBytes(64); $k.Dispose()
  return @{ aes = [byte[]]$b[0..31]; mac = [byte[]]$b[32..63] }
}

function Mac-Of([byte[]]$key, [byte[]]$data) {
  $h = New-Object Security.Cryptography.HMACSHA256 -ArgumentList (,$key)
  $m = $h.ComputeHash($data); $h.Dispose()
  return [Convert]::ToBase64String($m)
}

function New-Key {
  if (Test-Path $KeyFile) { throw "There already is a key: $KeyFile. A new one would stop updates for everybody, so nothing was changed." }
  $pass = $Password
  if (-not $testing) {
    Write-Host "Pick a password for the key, at least 12 characters. Keep it in your password manager."
    $pass = Ask-Password "Password"
    if ($pass -cne (Ask-Password "Once more")) { throw "Those two weren't the same. Nothing was made." }
  }
  if ($pass.Length -lt 12) { throw "That password is too short. Nothing was made." }
  $ec = [Security.Cryptography.ECDsa]::Create([Security.Cryptography.ECCurve]::CreateFromFriendlyName("nistP256"))
  $p = $ec.ExportParameters($true)
  $public = [Convert]::ToBase64String([byte[]]($p.Q.X + $p.Q.Y))
  $salt = Random-Bytes 16; $iv = Random-Bytes 16; $rounds = 600000
  $k = Lock-Keys $pass $salt $rounds
  $aes = [Security.Cryptography.Aes]::Create()
  $aes.Key = $k.aes; $aes.IV = $iv
  $box = $aes.CreateEncryptor().TransformFinalBlock($p.D, 0, $p.D.Length)
  $file = [ordered]@{ what = "Lobby Tapes release key. Keep it to yourself."; public = $public; rounds = $rounds; salt = [Convert]::ToBase64String($salt)
    iv = [Convert]::ToBase64String($iv); key = [Convert]::ToBase64String($box); check = (Mac-Of $k.mac ([byte[]]($salt + $iv + $box + $p.Q.X + $p.Q.Y))) }
  New-Item -ItemType Directory -Force (Split-Path -Parent $KeyFile) | Out-Null
  [IO.File]::WriteAllText($KeyFile, ($file | ConvertTo-Json))
  $null = Open-Key $pass   # can it be opened again?
  Write-Host ""
  Write-Host "The key is in $KeyFile"
  Write-Host "1. Copy that file to a USB stick. Not to GitHub, Discord or a chat."
  Write-Host "2. Send Claude only this line. It isn't secret:"
  Write-Host ""
  Write-Host $public
  Write-Host ""
}

function Open-Key([string]$pass) {
  if (-not (Test-Path $KeyFile)) { throw "There's no key at $KeyFile. Put your copy there, or run this with new-key if you never made one." }
  $f = Get-Content $KeyFile -Raw | ConvertFrom-Json
  $salt = [Convert]::FromBase64String($f.salt); $iv = [Convert]::FromBase64String($f.iv)
  $box = [Convert]::FromBase64String($f.key); $q = [Convert]::FromBase64String($f.public)
  $k = Lock-Keys $pass $salt $f.rounds
  if ((Mac-Of $k.mac ([byte[]]($salt + $iv + $box + $q))) -cne $f.check) { throw "That's not the password, or the key file is damaged." }
  $aes = [Security.Cryptography.Aes]::Create()
  $aes.Key = $k.aes; $aes.IV = $iv
  $p = New-Object Security.Cryptography.ECParameters
  $p.Curve = [Security.Cryptography.ECCurve]::CreateFromFriendlyName("nistP256")
  $point = New-Object Security.Cryptography.ECPoint
  $point.X = [byte[]]$q[0..31]; $point.Y = [byte[]]$q[32..63]
  $p.Q = $point
  $p.D = $aes.CreateDecryptor().TransformFinalBlock($box, 0, $box.Length)
  return [Security.Cryptography.ECDsa]::Create($p)
}

function Sign-List([string]$file, [string]$pass) {
  $data = [IO.File]::ReadAllBytes($file)
  $ec = Open-Key $pass
  $sig = $ec.SignData($data, $sha)
  if ($sig.Length -ne 64 -or -not $ec.VerifyData($data, $sig, $sha)) { throw "The signature didn't come out right. Nothing was signed." }
  [IO.File]::WriteAllText("$file.sig", [Convert]::ToBase64String($sig) + "`n")
}

function Sign-Newest {
  $dir = Join-Path $home_ "to upload"
  New-Item -ItemType Directory -Force $dir | Out-Null
  Remove-Item (Join-Path $dir "*") -Force
  $file = Join-Path $dir "update.json"
  $page = "https://github.com/$repo/releases"
  try { Invoke-WebRequest -UseBasicParsing "$page/latest/download/update.json" -OutFile $file }
  catch { throw "The newest release has no list yet. The build puts it there about 20 minutes after you publish. Try again then." }
  $u = Get-Content $file -Raw -Encoding UTF8 | ConvertFrom-Json
  Write-Host ""
  Write-Host "Build $($u.build), version $($u.version)"
  Write-Host $u.notes
  Write-Host ""
  Write-Host "Is this the release you just made yourself? Once it's signed, every PC and server installs it."
  if ((Read-Host "Type the build number to sign it") -ne "$($u.build)") { Remove-Item $file; Write-Host "Nothing was signed."; return }
  Sign-List $file (Ask-Password "Password of the key")
  Remove-Item $file
  Write-Host ""
  Write-Host "Signed. Now drag update.json.sig from the folder that opens onto the release page, wait until it's there, and press Update release."
  Start-Process explorer.exe "`"$dir`""
  Start-Process "$page/edit/build-$($u.build)"
}

switch ($What) {
  "new-key" { New-Key }
  "sign" { if ($List) { Sign-List $List $(if ($testing) { $Password } else { Ask-Password "Password of the key" }) } else { Sign-Newest } }
  default { throw "Use new-key, or nothing to sign the newest release." }
}
