# Working in this repo

Read `README.md` first — it is the single handoff. This repo is small
(~100 source files); open only the files the task needs.

## Do not read these (they flood an agent's context for no benefit)

- `src/gen/assets.cpp` and `include/gen/assets.h` — generated font and
  bitmap data, ~1.3 MB / 21k lines. Never open or print them. They are
  produced by `tools/gen_assets.py`; edit that or the `assets/` sources,
  then regenerate — never hand-edit the output.
- `assets/` — fonts, images and the OUI / company `.dat` blobs (binary).
- `.pio/`, `build/`, `*.bin`, `*.elf`, and the screenshots in `docs/ui/`.

Don't dump the whole tree (`cat`-ing many files, `ls -R`, recursive
greps over `.pio/`). List files with `git ls-files` and read individual
sources on demand. If you need to search, scope it to `src/` and
`include/` and exclude `src/gen/`.

## Scope

Keep testing to equipment and networks you own or are authorized to
test. This is a research/diagnostics device; do not add functionality
whose only purpose is to disrupt networks or devices you don't own.
Preserve local edits.
