# Prior versions found on this machine

For reference while deciding what (if anything) to port into v3. Not
copied automatically — nothing here has been touched.

| Location | Notes |
|---|---|
| `OneDrive/Documents/ProjectSkullBreaker` | Most actively developed tree — has a real README.md, README.local.md with v90 changelog notes (Find My / OpenHaystack owner-test mode, Tools SD workspace, wrench icon, etc.), many versioned `CHANGELOG_vNN.md` and feature `.md`/`.diff` files, `.pio`/`.vscode` present (PlatformIO project). Has its own `.git`. |
| `Downloads/Project-Skull-Breaker-V2-DRAM-fixed` | PlatformIO project, `src`/`include`/`data`/`tools`, `SAFE_24GHZ_VALIDATION.txt`, GitHub Actions workflow (`.github`). README describes hardware: ESP32 (esp32dev), ILI9341 display, NRF24L01+ ×2, CC1101 sub-GHz, SD+LittleFS, 5-button pad. |
| `Downloads/Project-Skull-Breaker-V2-safe-24ghz/...` | Same structure/README as above, a "safe 2.4GHz" variant. |
| `Downloads/SkullBreaker-v1-patched/skull-breaker-fixed` | A patched v1 tree. Not inspected in detail. |
| `Downloads/ProjectSkullBreaker_v96_9_2Ghz_UI_Handoff_Patch/ProjectSkullBreaker` | A v96 patch bundle, named as a "UI Handoff Patch" — may itself contain earlier handoff notes worth reusing. |
| `Downloads/Skull` | Not inspected. |
| `.cursor/projects/...ProjectSkullBreaker` / `.trae/...` | Editor/tool metadata referencing the project, not the project itself. |

## Suggested next step
Before writing any v3 code, open `OneDrive/Documents/ProjectSkullBreaker`
(it looks like the most current/complete tree — has the highest version
numbers, e.g. v90) and decide:
- Start v3 as a copy of that tree, cleaned up, or
- Start v3 fully fresh and port individual modules in as needed.

Either way, record the decision in `STATUS.md` and `CHANGELOG.md` once
made, per the protocol in `AGENTS.md`.
