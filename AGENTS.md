# AGENTS.md — Read this first, every AI, every session

This file is the entry point for **any** AI assistant working on Project Skull
Breaker v3 — Claude, ChatGPT, Gemini, Cursor, Copilot, or anything else a
human points at this folder. It exists so that:

1. Multiple different AI tools can work on this project without stepping on
   each other.
2. If one AI runs out of credits, crashes, or gets closed mid-task, the
   **next** AI (same tool or a different one) can open this folder and
   continue exactly where the last one stopped — no re-explaining needed.

## The protocol (follow this every single session)

### On starting a session
1. Read [`STATUS.md`](./STATUS.md) first. It has the current state, what was
   just done, what's next, and any open blockers.
2. Read [`.ai/state.json`](./.ai/state.json) for the same info in
   machine-readable form (useful if you're a tool that parses JSON better
   than prose).
3. Skim [`CHANGELOG.md`](./CHANGELOG.md) for recent history if you need more
   context than STATUS.md gives you.
4. Check [`TASKS.md`](./TASKS.md) for the open task list.

### While working
- Keep changes small and commit-sized. If this is a git repo, commit as you
  go with clear messages (see Git section below).
- If you make a decision that another AI/human would need to know about
  (why you chose an approach, a tradeoff, a thing you deliberately did NOT
  do), write it down in STATUS.md or CHANGELOG.md. Don't leave it only in
  your own chat transcript — the next AI can't see that.

### Before you stop (ALWAYS do this, even if the task feels unfinished)
1. Update `STATUS.md`:
   - What you just did.
   - What state the code/project is in right now (does it build? is it
     tested? is something half-done and risky to touch?).
   - The very next step, as a concrete action, not a vague goal.
   - Any blockers, open questions, or things only the human can decide.
2. Update `.ai/state.json` to match (same facts, structured).
3. Append a dated entry to `CHANGELOG.md`.
4. If anything is broken or left mid-edit, say so loudly at the top of
   STATUS.md under `## ⚠️ In-progress / unstable` — don't bury it.

This is the whole trick: **the files are the shared memory**, not any one
AI's context window. Treat STATUS.md like a whiteboard the next shift reads
before touching anything.

## Project context

Project Skull Breaker is an ESP32-S3 multi-radio handheld research/
diagnostics device (Wi-Fi, BLE, 2.4 GHz, Sub-GHz, GPS, IR). This is v3 — a
fresh folder, started clean rather than branching off the old v1/v2 trees.
See `README.md` for the human-facing overview and `docs/PRIOR_VERSIONS.md`
for what exists in the older v1/v2 project folders on this machine, in case
code or docs need to be ported over.

**Scope guardrail for any AI touching this repo:** this is a research/
hobbyist hardware device. Do not add functionality whose only purpose is to
disrupt or deny service to networks or devices you/the user don't own or
don't have explicit authorization to test. If a feature request is
ambiguous about authorization, ask the human rather than assuming.

## Git conventions
- Small, descriptive commits. One logical change per commit.
- Commit message first line = what changed, imperative mood ("Add GPS
  logging module", not "added stuff").
- Don't rewrite history other AIs may have already pulled.

## Tool-specific notes
- **Claude Code / Claude**: honors this file automatically as project
  context alongside its own CLAUDE.md.
- **ChatGPT**: if given repo access (upload, a connector, or a pasted
  STATUS.md), read this file and STATUS.md first before answering "what's
  the state of this project?". If ChatGPT only has chat access (no file
  access), ask the human to paste the current `STATUS.md` — that's enough
  to get full context without re-explaining the whole project.
- **Any other agent/tool**: same rule — STATUS.md and .ai/state.json are the
  source of truth, not this chat history, not your memory.
