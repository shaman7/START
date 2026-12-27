# Generate local-only START credentials. This script never sends secrets to GitHub.
$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
$TemplatePath = Join-Path $RepoRoot "include/project_secrets.h.example"
$SecretsPath = Join-Path $RepoRoot "include/project_secrets.h"

if (-not (Test-Path -LiteralPath $TemplatePath -PathType Leaf)) {
    throw "Не найден шаблон: $TemplatePath"
}
if (Test-Path -LiteralPath $SecretsPath) {
    throw "Файл project_secrets.h уже существует. Скрипт не перезаписывает его."
}

function New-HexSecret([int]$ByteCount) {
    $bytes = New-Object byte[] $ByteCount
    $rng = [System.Security.Cryptography.RandomNumberGenerator]::Create()
    try {
        $rng.GetBytes($bytes)
    }
    finally {
        $rng.Dispose()
    }
    return ([System.BitConverter]::ToString($bytes)).Replace("-", "").ToLowerInvariant()
}

$apSeed = New-HexSecret 32
$authUser = "start-" + (New-HexSecret 4)
$authPassword = New-HexSecret 24
$otaPassword = New-HexSecret 24

$content = @"
#pragma once
// Сгенерировано локально. Не публиковать и не добавлять в Git.
#define START_SECRETS_CONFIGURED 1
#define START_AP_PASSWORD "$apSeed"
#define START_AUTH_USER "$authUser"
#define START_AUTH_PASSWORD "$authPassword"
#define START_ARDUINO_OTA_PASSWORD "$otaPassword"
"@

$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText($SecretsPath, $content, $utf8NoBom)

Write-Host ""
Write-Host "Локальный файл секретов создан: include/project_secrets.h" -ForegroundColor Green
Write-Host "Setup AP: уникальный пароль будет показан самой платой на CYD/Serial."
Write-Host ""
Write-Host "Сохраните эти данные в менеджере паролей:"
Write-Host "Web UI username: $authUser"
Write-Host "Web UI password: $authPassword"
Write-Host "ArduinoOTA password: $otaPassword"
Write-Host ""
Write-Host "Файл исключён из Git. Не отправляйте его в чат и не добавляйте в репозиторий."
