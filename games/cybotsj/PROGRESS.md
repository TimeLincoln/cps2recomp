# Cyberbots (Japan): progress

*Cyberbots: Fullmetal Madness*, Japan 950420 (ROM set `cybotsj`), on the CPS-2 board. Added 2026-12-04, because strygo's English
Restoration is made for it.

## What is this game's own

- **The program is the European one with code and tables moved** by a few bytes: `tools/portmap.py` places 96.3% of its instructions
  here, and no variable the sources name moved. `family.h` lists the places, one of them by hand (the end of the colour tables).
- **Its sources** are the European set's (`sources = cybots`), which name their places as `At(0x...)` since this game came.
- **The story**: every scene in Japanese, and a chapter title on the versus screen, which the European release does not show.
- **Translated code**: the European entries moved by portmap, then `make explore` and the ladder's own: 10,414 entries.
- The PalMod colours are in `cybj.04`. The tables are the European set's, byte for byte.

## The English Restoration (`patched/`)

- `cybotsru`, rc1: three program files and the graphics. It changes code at 25 places and puts its text in free space from 3EF300 on; no
  table the sources read is moved.

## The checks (2026-12-04)

- Translated code against the interpreter, frame by frame, the stock set and the restoration: versus (12,000 frames) and the ladder
  (40,000, the whole story to the staff roll), all the same. On the stock set nothing is left to the interpreter there.
- The European set, whose sources changed (`At()`): the same over the ladder (40,000), and `check-widescreen`.
- `check-rollback`, 6,000 frames: the stock set and the restoration.
- `check-widescreen` passes. On the restoration it ends in FAILED only because it counts interpreted instructions, which a patched set
  always has.
- Looked at in pictures: the story, the model viewer and the colour editor with four machines on each set, the launcher's tile and its
  sets starting, the side art's frames.

## Next

- Nobody has played it by hand yet.
- Its stages are not guests in the other games (they are the European set's).
