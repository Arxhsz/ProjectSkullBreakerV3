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
| `v3_wordmark_reference.webp` | User's skull + "V3" art; the V3 lettering is traced into `WORDMARK_V3` | project's own |
| `fonts/RussoOne-Regular.ttf` | Russo One, by Jovanny Lemonad (logo, headings) | SIL OFL 1.1, see `fonts/RussoOne-OFL.txt` |
| `fonts/ChakraPetch-*.ttf` | Chakra Petch, by The Chakra Petch Project Authors (menu text) | SIL OFL 1.1, see `fonts/ChakraPetch-OFL.txt` |
| `fonts/ShareTechMono-Regular.ttf` | Share Tech Mono, by Carrois Type Design (boot log, values) | SIL OFL 1.1, see `fonts/ShareTechMono-OFL.txt` |
| `fonts/JetBrainsMono-Variable.ttf` | JetBrains Mono, by The JetBrains Mono Project Authors | SIL OFL 1.1, see `fonts/JetBrainsMono-OFL.txt` |

Icons and their hover animations are drawn in code inside `tools/gen_assets.py`
(no external icon set). The Classic V2 layout's 5x7 pixel font is V2's own glyph
table (from the user's Project-SKULLBREAKER-v2 repo), emitted as `FONT_PX2`/`FONT_PX3`.
Inter and JetBrains Mono are no longer used by the firmware (kept for reference).
