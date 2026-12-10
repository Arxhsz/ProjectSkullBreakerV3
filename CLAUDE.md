# CLAUDE.md — project-specific notes for Claude

This is Project Skull Breaker v3. Before anything else, read `AGENTS.md`
and `STATUS.md` in this folder — they are the live source of truth for
project state and apply to every AI, Claude included.

## How to work in this repo
1. Read `STATUS.md` + `.ai/state.json` first, every session.
2. Make small, committed changes.
3. Before ending the session, update `STATUS.md`, `.ai/state.json`, and
   append to `CHANGELOG.md` — see `AGENTS.md` for the exact protocol.
4. Keep `TASKS.md` current as items get done or added.

## Project type
ESP32-S3 handheld multi-radio research/diagnostics device (PlatformIO +
Arduino framework, once code exists). No build system is set up yet in
this v3 folder — see `docs/PRIOR_VERSIONS.md` for prior `platformio.ini`
layouts to reference.
