# checkpoint.ps1
# Quick helper so a human (or an AI shelling out) can append a timestamped
# checkpoint line to CHANGELOG.md without hand-formatting the date.
#
# Usage:
#   ./scripts/checkpoint.ps1 "Ported GPS module from v2, builds clean"
#
# This does NOT replace updating STATUS.md / .ai/state.json by hand per
# AGENTS.md — it just makes the changelog part fast.

param(
    [Parameter(Mandatory = $true)]
    [string]$Note
)

$date = Get-Date -Format "yyyy-MM-dd"
$entry = "`n## $date`n- $Note`n"
Add-Content -Path (Join-Path $PSScriptRoot "..\CHANGELOG.md") -Value $entry -Encoding utf8
Write-Host "Appended to CHANGELOG.md: $Note"
Write-Host "Reminder: also update STATUS.md and .ai/state.json (see AGENTS.md)."
