param(
    [Parameter(Mandatory = $true)][string]$PackagePath,
    [string]$ExpectedAssetsPath,
    [string]$ExpectedDatabasePath
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

function Fail([string]$Message) {
    Write-Error $Message
    exit 1
}

function Require-File([string]$RelativePath) {
    $path = Join-Path $PackagePath $RelativePath
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        Fail "发布包缺少文件：$RelativePath"
    }
}

function Read-Manifest([string]$Path) {
    $values = @{}
    Get-Content -LiteralPath $Path -Encoding UTF8 | ForEach-Object {
        if ([string]::IsNullOrWhiteSpace($_) -or $_.StartsWith('#')) { return }
        $parts = $_ -split "`t", 2
        if ($parts.Count -eq 2) { $values[$parts[0].Trim()] = $parts[1].Trim() }
    }
    return $values
}

if (-not (Test-Path -LiteralPath $PackagePath -PathType Container)) {
    Fail "发布目录不存在：$PackagePath"
}

$requiredFiles = @(
    "IsaacLens.exe", "IsaacLens.Agent.dll", "isaac_lens.db",
    "sqlite3.dll", "msvcp140.dll", "vcruntime140.dll",
    "isaac_lens.manifest.tsv", "isaac_lens.report.json",
    "item_metadata.tsv", "item_search_aliases_zh.tsv", "item_pools_repp.tsv",
    "wiki_items.tsv", "wiki_items_zh.tsv", "wiki_enemies_zh.tsv",
    "enemy_room_locations.tsv",
    "wiki_pocket_zh.tsv", "recommendation_rules.tsv", "item_effects.tsv",
    "basement_notebook_texture.png"
)
$requiredFiles | ForEach-Object { Require-File $_ }
foreach ($runtimeName in @('msvcp140.dll', 'vcruntime140.dll')) {
    $runtimeVersion = (Get-Item -LiteralPath (Join-Path $PackagePath $runtimeName)).VersionInfo
    if ($runtimeVersion.FileMajorPart -ne 14 -or $runtimeVersion.FileMinorPart -lt 51) {
        Fail "C++ 运行库版本低于当前编译工具要求：$runtimeName。"
    }
}

# The enemy projection is intentionally kept at the same 677 entity keys as
# the canonical offline catalogue. Validate both the row shape and uniqueness
# before any release is handed to the user.
$enemyTsvPath = Join-Path $PackagePath "wiki_enemies_zh.tsv"
$enemyKeys = New-Object 'System.Collections.Generic.HashSet[string]'
$enemyRows = 0
Get-Content -LiteralPath $enemyTsvPath -Encoding UTF8 | ForEach-Object {
    if ([string]::IsNullOrWhiteSpace($_) -or $_.StartsWith('#')) { return }
    $columns = $_.Split([char]9)
    if ($columns.Count -ne 11) { Fail "怪物 TSV 列数异常：$($columns.Count)。" }
    $key = "$($columns[0]).$($columns[1]).$($columns[2])"
    if (-not $enemyKeys.Add($key)) { Fail "怪物 TSV 存在重复实体键：$key。" }
    if ($_.Contains('class="wikitable"') -or $_.Contains('{{') -or $_.Contains('}}') -or
        $_.Contains('缓存补全') -or $_.Contains('行动说明见中文维基原条目')) {
        Fail "怪物 TSV 仍包含未清理的页面标记或占位内容：$key。"
    }
    ++$enemyRows
}
if ($enemyRows -ne 677 -or $enemyKeys.Count -ne 677) {
    Fail "怪物 TSV 数量异常：行数=$enemyRows，唯一键=$($enemyKeys.Count)，预期均为 677。"
}

$roomTsvPath = Join-Path $PackagePath "enemy_room_locations.tsv"
$roomKeys = New-Object 'System.Collections.Generic.HashSet[string]'
$roomRows = 0
Get-Content -LiteralPath $roomTsvPath -Encoding UTF8 | ForEach-Object {
    if ([string]::IsNullOrWhiteSpace($_) -or $_.StartsWith('#')) { return }
    $columns = $_.Split([char]9)
    if ($columns.Count -ne 8) { Fail "怪物房间投影列数异常：$($columns.Count)。" }
    $key = $columns[0]
    if (-not $enemyKeys.Contains($key)) { Fail "房间投影包含未知怪物键：$key。" }
    if (-not $roomKeys.Add($key)) { Fail "房间投影存在重复实体键：$key。" }
    ++$roomRows
}
if ($roomRows -gt $enemyKeys.Count) {
    Fail "房间投影键数量超过怪物目录：$roomRows。"
}

foreach ($directory in @("item_icons", "enemy_icons", "player_portraits", "ui_icons", "fonts", "media")) {
    if (-not (Test-Path -LiteralPath (Join-Path $PackagePath $directory) -PathType Container)) {
        Fail "发布包缺少资源目录：$directory"
    }
}

$manifestPath = Join-Path $PackagePath "isaac_lens.manifest.tsv"
$manifest = Read-Manifest $manifestPath
if (-not $manifest.ContainsKey("schema_version")) { Fail "数据库清单缺少 schema_version。" }
if (-not $manifest.ContainsKey("database_sha256")) { Fail "数据库清单缺少 database_sha256。" }
$manifestSchema = 0
if (-not [int]::TryParse($manifest["schema_version"], [ref]$manifestSchema) -or
    $manifestSchema -lt 1 -or $manifestSchema -gt 3) {
    Fail "数据库清单版本不受当前程序支持：$($manifest['schema_version'])。"
}
$databasePath = Join-Path $PackagePath "isaac_lens.db"
$databaseHash = (Get-FileHash -LiteralPath $databasePath -Algorithm SHA256).Hash.ToLowerInvariant()
if ($databaseHash -ne $manifest["database_sha256"].ToLowerInvariant()) {
    Fail "数据库 SHA256 与清单不一致。"
}

$reportPath = Join-Path $PackagePath "isaac_lens.report.json"
try {
    $report = Get-Content -LiteralPath $reportPath -Raw -Encoding UTF8 | ConvertFrom-Json
} catch {
    Fail "数据库报告不是有效 JSON：$($_.Exception.Message)"
}
if ([int]$report.schema_version -ne $manifestSchema) {
    Fail "数据库报告 schema_version 与清单不一致。"
}
if ([string]$report.database_sha256 -ne $databaseHash) {
    Fail "数据库报告 SHA256 与数据库不一致。"
}
if ($null -ne $report.validation -and
    [int]$report.validation.schema_version -ne $manifestSchema) {
    Fail "数据库报告内部校验版本与清单不一致。"
}

$minimumCounts = @{
    item_icons = 700
    enemy_icons = 650
    player_portraits = 35
    ui_icons = 20
    media = 7000
}
foreach ($entry in $minimumCounts.GetEnumerator()) {
    $count = (Get-ChildItem -LiteralPath (Join-Path $PackagePath $entry.Key) -File -Recurse).Count
    if ($count -lt $entry.Value) {
        Fail "资源数量异常：$($entry.Key)=$count，最低要求=$($entry.Value)。"
    }
}

$metadataIds = New-Object 'System.Collections.Generic.HashSet[int]'
Get-Content -LiteralPath (Join-Path $PackagePath "item_metadata.tsv") -Encoding UTF8 |
    Select-Object -Skip 1 | ForEach-Object {
        $columns = $_ -split "`t"
        $id = 0
        if ($columns.Count -gt 0 -and [int]::TryParse($columns[0], [ref]$id)) {
            [void]$metadataIds.Add($id)
        }
    }
$iconIds = New-Object 'System.Collections.Generic.HashSet[int]'
Get-ChildItem -LiteralPath (Join-Path $PackagePath "item_icons") -Filter "*.png" -File -Recurse |
    ForEach-Object {
        $id = 0
        if ([int]::TryParse($_.BaseName, [ref]$id)) { [void]$iconIds.Add($id) }
    }
$missingIconIds = @($metadataIds | Where-Object { -not $iconIds.Contains($_) } | Sort-Object)
$extraIconIds = @($iconIds | Where-Object { -not $metadataIds.Contains($_) } | Sort-Object)

if ($ExpectedAssetsPath) {
    if (-not (Test-Path -LiteralPath $ExpectedAssetsPath -PathType Container)) {
        Fail "完整资源基线不存在：$ExpectedAssetsPath"
    }
    $expectedDatabase = Join-Path $ExpectedAssetsPath "isaac_lens.db"
    $expectedHash = (Get-FileHash -LiteralPath $expectedDatabase -Algorithm SHA256).Hash.ToLowerInvariant()
    $acceptedDatabaseHashes = @($expectedHash)
    if ($ExpectedDatabasePath) {
        if (-not (Test-Path -LiteralPath $ExpectedDatabasePath -PathType Leaf)) {
            Fail "指定的发布数据库基线不存在：$ExpectedDatabasePath"
        }
        $acceptedDatabaseHashes += (Get-FileHash -LiteralPath $ExpectedDatabasePath -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    if ($acceptedDatabaseHashes -notcontains $databaseHash) { Fail "发布包数据库与完整资源基线不一致。" }
    foreach ($directory in @("item_icons", "enemy_icons", "player_portraits", "ui_icons", "fonts", "media")) {
        $expected = (Get-ChildItem -LiteralPath (Join-Path $ExpectedAssetsPath $directory) -File -Recurse).Count
        $actual = (Get-ChildItem -LiteralPath (Join-Path $PackagePath $directory) -File -Recurse).Count
        if ($actual -ne $expected) { Fail "$directory 文件数量与完整资源基线不一致。" }
    }
}

$controllerHash = (Get-FileHash -LiteralPath (Join-Path $PackagePath "IsaacLens.exe") -Algorithm SHA256).Hash.ToLowerInvariant()
$agentHash = (Get-FileHash -LiteralPath (Join-Path $PackagePath "IsaacLens.Agent.dll") -Algorithm SHA256).Hash.ToLowerInvariant()
$manifestHash = (Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash.ToLowerInvariant()
$validatedAt = (Get-Date).ToString("o")
$result = [ordered]@{
    schema = 2
    validated_at = $validatedAt
    manifest_schema = $manifestSchema
    controller_sha256 = $controllerHash
    agent_sha256 = $agentHash
    manifest_sha256 = $manifestHash
    database_sha256 = $databaseHash
    database_bytes = (Get-Item -LiteralPath $databasePath).Length
    total_files = (Get-ChildItem -LiteralPath $PackagePath -File -Recurse).Count
    item_icon_ids = $iconIds.Count
    metadata_item_ids = $metadataIds.Count
    missing_item_icon_ids = $missingIconIds
    extra_item_icon_ids = $extraIconIds
    validation = "passed"
}
$resultPath = Join-Path $PackagePath "release_validation.json"
[System.IO.File]::WriteAllText($resultPath, ($result | ConvertTo-Json -Depth 5),
    [System.Text.UTF8Encoding]::new($false))

$identityLines = @(
    "identity_schema`t1",
    "validated_at`t$validatedAt",
    "controller_sha256`t$controllerHash",
    "agent_sha256`t$agentHash",
    "protocol_source`tIsaacLens.Agent.dll",
    "manifest_schema`t$manifestSchema",
    "manifest_sha256`t$manifestHash",
    "database_sha256`t$databaseHash",
    "resource_profile`trepentance_plus"
)
[System.IO.File]::WriteAllLines(
    (Join-Path $PackagePath "runtime_identity.tsv"), $identityLines,
    [System.Text.UTF8Encoding]::new($false))

Write-Host "发布校验通过。缺失图标 ID：$($missingIconIds -join ',')；额外图标 ID：$($extraIconIds -join ',')" -ForegroundColor Green
