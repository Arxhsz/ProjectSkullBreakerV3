# assets/

Sources for the firmware's UI graphics. `tools/gen_assets.py` turns these
into `include/gen/assets.h` + `src/gen/assets.cpp` (8-bit alpha masks the
firmware tints with the active theme color). Re-run it after changing
anything here:

    python tools/gen_assets.py

| File | What | License |
|---|---|---|
| `logo.png` | Project Skull Breaker logo (user-supplied) | project's own |
| `splash_reference.gif` | User's reference for the splash motion (not used in firmware) | project's own |
| `fonts/InterVariable.ttf` | Inter, by The Inter Project Authors | SIL OFL 1.1, see `fonts/Inter-LICENSE.txt` |
| `fonts/JetBrainsMono-Variable.ttf` | JetBrains Mono, by The JetBrains Mono Project Authors | SIL OFL 1.1, see `fonts/JetBrainsMono-OFL.txt` |

Icons are drawn in code inside `tools/gen_assets.py` (no external icon set).
