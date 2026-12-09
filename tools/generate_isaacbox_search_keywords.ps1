param(
    [string]$Commit = '42d0c64669f9ec2f7a73d4fb52478330a21349b5'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$output = Join-Path $root 'src/controller/isaacbox_search_keywords.h'
$base = "https://raw.githubusercontent.com/NOTF-API/IsaacBoxClient/$Commit/public/search"
$catalogs = @(
    Invoke-RestMethod -Uri "$base/items.json"
    Invoke-RestMethod -Uri "$base/pocketitems.json"
)

$rows = foreach ($catalog in $catalogs) {
    foreach ($property in $catalog.PSObject.Properties) {
        if ($property.Name -notmatch '^([ctkp])(\d+)$') { continue }
        $kind = $Matches[1]
        $id = [int]$Matches[2]
        $terms = @($property.Value) | ForEach-Object {
            ([string]$_).Trim().TrimEnd('$').ToLowerInvariant()
        } | Where-Object { $_ -ne '' } | Select-Object -Unique
        if ($terms.Count -eq 0) { continue }
        $escaped = (($terms -join "`n") -replace '\\', '\\' -replace '"', '\"' -replace "`n", '\n')
        [pscustomobject]@{ Kind = $kind; Id = $id; Escaped = $escaped }
    }
}
$rows = @($rows | Sort-Object Kind, Id)
$lines = [System.Collections.Generic.List[string]]::new()
$lines.Add('// Generated search vocabulary from NOTF-API/IsaacBoxClient.')
$lines.Add("// Source commit: $Commit")
$lines.Add('// Source: public/search/items.json and public/search/pocketitems.json')
$lines.Add('// The project owner confirmed authorization for the third-party search terms.')
$lines.Add('// A trailing $ in the source marks attribution, not a literal search character.')
$lines.Add('#pragma once')
$lines.Add('#include <algorithm>')
$lines.Add('#include <iterator>')
$lines.Add('#include <string_view>')
$lines.Add('#include <utility>')
$lines.Add('namespace isaac_lens::controller::isaacbox_search {')
$lines.Add('struct KeywordRow { char kind; int id; const wchar_t* words; };')
$lines.Add('inline constexpr KeywordRow kKeywords[] = {')
foreach ($row in $rows) {
    $lines.Add("    {'$($row.Kind)', $($row.Id), L`"$($row.Escaped)`"},")
}
$lines.Add('};')
$lines.Add('inline std::wstring_view KeywordsFor(char kind, int id) noexcept {')
$lines.Add('    const auto* first = std::begin(kKeywords);')
$lines.Add('    const auto* last = std::end(kKeywords);')
$lines.Add('    const auto* found = std::lower_bound(first, last, std::pair{kind, id},')
$lines.Add('        [](const KeywordRow& row, const std::pair<char, int>& key) {')
$lines.Add('            return std::pair{row.kind, row.id} < key;')
$lines.Add('        });')
$lines.Add('    return found != last && found->kind == kind && found->id == id')
$lines.Add('        ? std::wstring_view(found->words) : std::wstring_view{};')
$lines.Add('}')
$lines.Add('} // namespace isaac_lens::controller::isaacbox_search')
[System.IO.File]::WriteAllLines($output, $lines, [System.Text.UTF8Encoding]::new($false))
Write-Output "Generated $($rows.Count) keyword rows: $output"
