# 1944: The Loop Master: progress

## How it is made (2026-12-06)

- **The ROM set** `1944u` (USA 000620) from the Internet Archive's VintageArcade item; every file's CRC32 is MAME's
  (`cps2.cpp`, `ROM_START( 1944u )`), the key's too. Two rows of graphics (four 4 MB files, four 1 MB), three buttons,
  Capcom's sound driver 1.80 (translated, not rewritten). The picture is horizontal (384 x 224), a vertical shooter
  drawn as every CPS-2 game is.
- **Other sets**: `1944` (Europe) and `1944j` (Japan), the same date. Deciphered and compared word by word with the add-game
  skill's survey method, each differs from the USA set only in the header (0000C2-0000DC) and a few words of data at
  14BDE2-14BE30 (the region's among them): both are `other_set`, and those words are `online_words`. Not run yet: a
  match between two regions' sets (`JOIN_ROM`), and a ROM check's bytes (if the boot has one) were not looked for.
- **Translated code**: `make explore` (free play and invincibility), then entries recorded from the ladder movie, the
  versus movie, attract, the test menu, made-up one- and two-player play and the sound test: 2,166 entries, 67,000
  instructions; the ladder run (130,000 frames) leaves none to the interpreter. The sound program is all translated.

## What is known of the game (loopmaster.h has the names)

- **Credits**: words at 921D50 (P1) and 921D70 (P2), FFFF in free play.
- **Free play**: the board's own: coin mode 0x12 (the record's first byte, 92CF56, and its copy 92CF43) puts FREE PLAY
  on the screens and Start takes no coin.
- **Settings**: the record at 92D0xx, filled from the board's memory as it starts: continue B5 (0 on), demo sound B3,
  difficulty B2 (0-7), vitality B8 (0-3), bombs B9 (0-4), endless BA, stage select BB, invincible BC. Found by stepping
  each test-menu row. The invincible byte is read in the player's task (00B6DA): with it set the energy is not taken
  at a hit.
- **The show's step** (byte 92215B): 00 start, 08 warning and logos, 10 the story then the title (from frame 855 on a cold
  start, the title's logo from about 1450 frames on), 18 on the demonstrations, 38 the title with a credit, 28 a game.
- **Stage** (word 9221A8, 0-15), set to 0 at a game's start (00481C is hooked for start at stage; the stage select board
  setting skips it). Sixteen stages, each ends with a boss; byte 922670's bit 7 is "a boss is on" (bit 0 the middle boss).
- **Players**: slots at 9223D8 and 9224D8, 0x100 apart: +04 X, +0A Y, +22 energy (the POW bar), +2C bombs. Score: BCD
  longs at 921D88 (P1) and 921D8C (P2).
- **Collision** is made of parts: each player and enemy is several sprite objects (the list at +30 of the slot), tested
  by the engine at 00E6xx. Not read yet: that is why this game has no hit boxes.
- **Music**: table at 9006 of the sound program, 0xF0 songs; heard in play: 1B (title and show), 03 (start), 0D (stage),
  0E (boss) and six that play as stages end. Only those are named.

## Checks (2026-12-06)

See the PR for the numbers of each.

- `make GAME=1944 check` ladder (free play + invincible, 40,000 frames) and versus (12,000), `check-blocks`,
  `check-release`, `check-rollback`, `check-online`, `make check` and `tools/audit.sh`: results in the PR.
- By hand: features off give the same `--hash-log` as the build with no sources (4,000 frames); a save state at 3,000
  resumes to equal hashes; run-ahead 1 and 2 equal run-ahead 0 (7,000 frames of the ladder); each Board choice reads back
  as the variable's value; 0 interpreter fallbacks in the 130,000-frame ladder.

## Not done / not tested by a person

- Hit boxes (see Collision). Fighter choice does not exist (one plane); no ships either (an energy bar).
- Nobody has played it by hand; its sound has not been listened to; the other sets' regional warning screens were not
  looked at beside the USA one; most songs are unnamed.
