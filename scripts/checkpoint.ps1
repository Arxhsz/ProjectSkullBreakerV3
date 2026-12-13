param([Parameter(Mandatory = $true)][string]$Note)

$Note = $Note.Trim()
if (!$Note -or $Note.Length -gt 300 -or $Note -match '[\r\n]') {
    throw 'Use one line of up to 300 characters.'
}
$path = Join-Path $PSScriptRoot '..\README.md'
$body = [IO.File]::ReadAllText($path)
$hits = [regex]::Matches($body, '(?m)^Latest update \(\d{4}-\d{2}-\d{2}\) - [^\r\n]*')
if ($hits.Count -ne 1) { throw 'Expected one latest update in README.md.' }
$hit = $hits[0]
$entry = "Latest update ($(Get-Date -Format yyyy-MM-dd)) - $Note"
$body = $body.Remove($hit.Index, $hit.Length).Insert($hit.Index, $entry)
[IO.File]::WriteAllText($path, $body, [Text.UTF8Encoding]::new($false))
