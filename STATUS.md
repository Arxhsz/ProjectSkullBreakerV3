# STATUS — read this first

> Every AI session updates this file before stopping. See `AGENTS.md` for
> the full protocol. This is the single source of truth for "what's going
> on right now" — more current than anyone's chat history.

**Last updated:** 2026-12-09
**Last updated by:** Claude (Sonnet 5.5), initial setup session
**Project phase:** 🟡 Bootstrapping — no firmware code ported yet

---

## ⚠️ In-progress / unstable
Nothing in progress. The project is freshly scaffolded and empty of code.

## What just happened
- Created `ProjectSkullBreakerV3/` as a clean folder (not a branch of the
  old v1/v2 trees found elsewhere on this machine).
- Set up the cross-AI handoff system: `AGENTS.md`, this file, `TASKS.md`,
  `CHANGELOG.md`, `.ai/state.json`.
- Initialized a local git repo (`git init`), no commits yet.
- No source code has been written or ported yet.

## Current state of the code
- `src/` exists but is empty. Nothing builds yet because there is nothing
  to build.
- No `platformio.ini` / build config yet — needs to be created or copied
  from an older version once the human decides what to carry over.

## Next step (concrete)
1. Ask the human which parts of the older v1/v2 project(s) should be
   carried into v3 (see `docs/PRIOR_VERSIONS.md` for what's available).
2. Once that's decided, bring over the relevant `platformio.ini` /
   `include/` / `src/` structure and commit it as the v3 baseline.
3. Make the first real commit and update this file + CHANGELOG.md.

## Open questions / needs a human decision
- Is v3 a fresh rewrite, or should it start from one of the existing
  v1/v2 checkouts (e.g. `Downloads/Project-Skull-Breaker-V2-DRAM-fixed`,
  `OneDrive/Documents/ProjectSkullBreaker`)? Not yet answered.
- Where should this folder ultimately live permanently (it currently sits
  in a temporary session workspace)? Not yet answered.
- Should this repo be pushed to GitHub (or another host) so that
  ChatGPT/other tools can get live read access via a connector, instead of
  relying on pasted files? Not yet answered — `gh` is not currently
  authenticated on this machine.

## How to resume if you are a different AI than last time
Read `AGENTS.md`, then this file, then `.ai/state.json`. You have
everything you need. Do not assume you know the plan from a chat transcript
you can't see — this file is more current than that.
