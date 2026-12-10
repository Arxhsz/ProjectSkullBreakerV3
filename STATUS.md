# STATUS — read this first

> Every AI session updates this file before stopping. See `AGENTS.md` for
> the full protocol. This is the single source of truth for "what's going
> on right now" — more current than anyone's chat history.

**Last updated:** 2026-12-09
**Last updated by:** Claude (Sonnet 5), pushed to GitHub
**Project phase:** 🟡 Bootstrapping — no firmware code ported yet
**Repo:** https://github.com/Arxhsz/ProjectSkullBreakerV3 (private)

---

## ⚠️ In-progress / unstable
Nothing in progress. The project is freshly scaffolded and empty of code.

## Decision log
- **v3 starts fresh — not ported from v1/v2.** User decided 2026-12-09.
  No code from the old trees (`OneDrive/Documents/ProjectSkullBreaker`,
  the `Downloads/Project-Skull-Breaker-V2-*` folders, etc.) will be copied
  in. `docs/PRIOR_VERSIONS.md` stays only as a reference for ideas, not a
  source to port from. Build everything in this repo from scratch going
  forward.

## What just happened
- Created `ProjectSkullBreakerV3/` as a clean folder (not a branch of the
  old v1/v2 trees found elsewhere on this machine).
- Set up the cross-AI handoff system: `AGENTS.md`, this file, `TASKS.md`,
  `CHANGELOG.md`, `.ai/state.json`.
- Initialized a local git repo (`git init`), no commits yet.
- No source code has been written or ported yet.

## Current state of the code
- `src/main.cpp` exists with a minimal, from-scratch sketch (serial boot
  message only — no radio/display/sensor code yet).
- `platformio.ini` targets `esp32-s3-devkitc-1` (Arduino framework) as a
  generic starting board config. Not yet built/flashed/verified on real
  hardware by an AI session — treat as unverified until someone builds it.

## Next step (concrete)
1. Verify the skeleton actually builds (`pio run`) on a machine with
   PlatformIO installed — not yet done from this session.
2. Decide the real pin map / board variant for the actual hardware (the
   old v1/v2 READMEs have pin maps in `docs/PRIOR_VERSIONS.md` if useful
   as reference only — not to be copied wholesale, per the fresh-start
   decision above).
3. Start adding modules one at a time (e.g. display driver first), each
   as its own commit, each noted in CHANGELOG.md.

## Open questions / needs a human decision
- Where should this folder ultimately live permanently (it currently sits
  in a temporary session workspace, but the GitHub repo is the durable
  backup regardless)? Not yet answered.
- ✅ Pushed to GitHub as a **private** repo:
  https://github.com/Arxhsz/ProjectSkullBreakerV3 — connect ChatGPT (or
  any other AI) to it via its GitHub/repo connector for live read access,
  instead of pasting files. It is private, so only accounts the owner
  grants access get to see it — don't make it public without asking.

## How to resume if you are a different AI than last time
Read `AGENTS.md`, then this file, then `.ai/state.json`. You have
everything you need. Do not assume you know the plan from a chat transcript
you can't see — this file is more current than that.
