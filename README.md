# Project Skull Breaker v3

A fresh, clean project folder for Skull Breaker v3. This folder is set up
so **any AI assistant** — Claude, ChatGPT, or others — can check the code,
understand exactly what's going on, and pick up the work right where a
previous session (yours or a different AI's) left off, even if that
session ran out of credits or got closed mid-task.

> This folder currently lives in a temporary session workspace on this
> machine. If you want it kept permanently, tell Claude where (e.g. a
> folder under Documents) and it'll move there — nothing is lost either
> way until you close this session without moving it.

## How the "any AI can pick up where it left off" system works

There's no magic real-time sync between different AI products — ChatGPT
and Claude don't share a brain. What actually makes this work is simpler
and more reliable: **the project folder itself is the shared memory.**

| File | Purpose |
|---|---|
| [`AGENTS.md`](./AGENTS.md) | The protocol. Every AI reads this first. |
| [`STATUS.md`](./STATUS.md) | Live "what's happening right now" doc — updated at the end of every session, by every AI. |
| [`.ai/state.json`](./.ai/state.json) | Same info as STATUS.md, machine-readable. |
| [`TASKS.md`](./TASKS.md) | Open task list. |
| [`CHANGELOG.md`](./CHANGELOG.md) | Dated history of what changed and why. |

The rule every AI follows (spelled out in full in `AGENTS.md`):
**read STATUS.md before touching anything, update STATUS.md before
stopping.** That's it. As long as every session does that, it doesn't
matter which AI, which day, or whether the last session finished cleanly
or got cut off mid-thought — the next one has everything it needs in the
files, not in a chat log it can't see.

## Getting ChatGPT (or another AI) to actually read this

ChatGPT can't see this folder by default — it has no filesystem access
unless you give it some. Pick whichever of these matches what you want:

1. **Easiest, works right now:** open `STATUS.md`, copy it, paste it into
   ChatGPT with "here's the current state of my project, read this
   first." That alone is enough context to continue a conversation about
   the project without re-explaining everything.
2. **Push this to a GitHub repo** (private is fine) and connect it to
   ChatGPT via its GitHub/repo connector, or give Claude Code repo access
   the same way. Then every AI with access reads `AGENTS.md` +
   `STATUS.md` straight from the repo — genuinely live, no copy-pasting.
   This machine isn't logged into `gh` yet; say the word and this can be
   set up.
3. **Upload the whole folder** as files/a zip into ChatGPT's own file
   upload if you don't want a GitHub repo — same idea, just pasted in
   bulk instead of cloned.

Option 2 is the real "any AI can check it live" setup. Options 1 and 3
work today with zero extra setup.

## Project background

Skull Breaker is an ESP32-S3-based multi-radio handheld research/
diagnostics device (Wi-Fi, BLE, 2.4 GHz, Sub-GHz, GPS, IR, display, SD
storage). Earlier versions (v1, v2, and various patch branches) exist
elsewhere on this machine — see [`docs/PRIOR_VERSIONS.md`](./docs/PRIOR_VERSIONS.md)
for where they are and what each contains. v3 starts as a clean folder;
nothing has been copied over yet, pending a decision on what to carry
forward (see `STATUS.md` → Open questions).

This is a personal research/hobbyist hardware project. See the "Scope
guardrail" note in `AGENTS.md` — the collaboration system doesn't change
what's appropriate to build; it just keeps every AI honest about state and
authorized scope.
