# Third-party pieces

Necronomicon's own code is in `src/` (except where noted below). The borrowed pieces:

| Piece | Where | Licence |
| --- | --- | --- |
| CLAP headers (the plug-in API) | `third_party/clap/` | MIT, © Alexandre Bique — text in `third_party/clap/LICENSE` (also `licenses/MIT-CLAP.txt` in the SP-16 ZIP) |
| Departure Mono by Helena Zhang (the screen font's glyphs) | `src/ui/font.h` | SIL Open Font License — text in `licenses/OFL-departure-mono.txt` |
| SP-16 screen extension headers from sp16plugins 0.2 (`7e9603d`) | `third_party/sp16plugins/sixteen/` | MIT — see `licenses/MIT-freesp16-sdk.txt` and `licenses/MIT-sp16plugins.txt` |
| Barlow SemiBold by Jeremy Tribby (the SP-16 page's font and its packed glyphs) | `assets/fonts/Barlow-SemiBold.ttf`, `src/ui/sp16_font.h` (made by `tools/sp16_font.py`) | SIL Open Font License 1.1 — text in `licenses/OFL-barlow.txt` |
| GCC runtime libraries in the SP-16 binary | libgcc and libstdc++ | GPL v3 with the GCC Runtime Library Exception — see `licenses/GPL-3.0.txt` and `licenses/GCC-runtime-exception.txt` |

Kerem Kiliç (Ellic Studio) provides `src/melodee_screen.h` under the [MIT licence](licenses/MIT-melodee-screen.txt).
