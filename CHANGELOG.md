# CHANGELOG

Dated, human-readable log of what changed and why. Append, don't rewrite
old entries. This is the project's long-term memory — more durable than
any single AI's context window.

## 2026-12-09 — Claude (Sonnet 5.5)
- Created the `ProjectSkullBreakerV3` project folder (clean slate, not a
  branch of the existing v1/v2 trees found elsewhere on this machine).
- Set up the cross-AI collaboration/handoff system: `AGENTS.md` (protocol
  any AI reads first), `STATUS.md` (live "what's happening now" doc),
  `TASKS.md` (open task list), `.ai/state.json` (machine-readable mirror
  of STATUS.md), and this changelog.
- `git init`'d the folder so history itself becomes a durable record.
- No firmware/application code written yet — this session was scaffolding
  only.
- Pushed to GitHub as a **private** repo:
  https://github.com/Arxhsz/ProjectSkullBreakerV3 — this is now the live
  copy other AI tools (ChatGPT, etc.) can connect to via a GitHub
  connector for real read access to current state.

## 2026-12-09 (later) — Claude (Sonnet 5)
- User decided: **v3 starts fresh**, nothing ported from v1/v2.
- Added a minimal PlatformIO skeleton to prove the toolchain: `platformio.ini`
  (`esp32-s3-devkitc-1`, Arduino framework, placeholder board/pins) and
  `src/main.cpp` (serial boot message + heartbeat, no feature code).
  Not yet build-verified (`pio run` hasn't been run from this session).
