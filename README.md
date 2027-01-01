# Skip_Cnf — skip the startup intro for CNF (GTA VI Xbox→PC runtime)

This small add-on skips the two **Bink 2 startup movies** that CNF 2.0 plays on every launch:

1. the 4K intro stinger opened while the title loads, and
2. the animated background of the start screen (the "account selection" screen) — 3840×2160, 450 frames.

After launch the start screen is just plain dark and waits for you to choose the account / press start. Nothing else in the game is touched: in-game cutscenes (2560×1440) and TV / phone videos (1920×1080) keep playing, and no game file is modified on disk.

Tested with:
- CNF build `ee424ca0e9` (CNF 2.0, `cnf.exe` 31,301,120 bytes)
- game build 1.0.2.1 (`game_scarlett_master.exe`, Series X)
- Windows 10 / 11 x64

## Files

| File | What it is |
|---|---|
| `bink_skip.dll` | The intro skipper. Hooks the title's calls to the Bink 2 runtime (`Bink2Scarlett.dll`). |
| `avrt.dll` | Loader / proxy. It is the CNF **truekeys starter** patched to also load `avrt_owned.dll` (the DLC add-on) and `bink_skip.dll` from `bin\`. It still forwards Windows' `avrt.dll` and starts truekeys exactly as the original starter did. |
| `src/` | Sources and build notes (GPL-3.0-or-later). |
| `LICENSE` | GPL-3.0-or-later. |

SHA-256:

```
f345e594a9f43a6b92813957c49876453c12aed13d37fa98dbe9ac72e3fe2a0c  avrt.dll
eb77cdbbae576d731c3a8325addc17018bf5c68bb055caeee69a4b4f79944574  bink_skip.dll
```

## Install

1. Close CNF and the game completely.
2. Open your CNF folder (the one with `launch.cmd` and `bin\`) and copy **both** `bink_skip.dll` and `avrt.dll` into `bin\` (next to `cnf.exe`). Confirm replacing the existing `avrt.dll` / `AVRT.dll` if asked.
3. DLC add-on (optional):
   - **Official "CNF – TrueKeys + DLC FIX" package** (`avrt_owned.dll`, `avrt_truekeys.dll`): nothing more to do — `avrt_owned.dll` is already in `bin\` and our `avrt.dll` loads it. `avrt_truekeys.dll` is no longer needed (our `avrt.dll` is that starter plus the extra loads).
   - **Older "CNF Owned Add-on" zip** whose file is `AVRT.dll`: rename it to `avrt_owned.dll` and keep it in `bin\`. (The older name `cnf_owned_addon.dll` is still accepted as a fallback if `avrt_owned.dll` is missing.)
   - If you do not use any DLC add-on, skip this step — a missing `avrt_owned.dll` is ignored.
4. Start the game as usual (`launch.cmd`).

> Windows does not distinguish `AVRT.dll` from `avrt.dll` — it is one file. Keep exactly one `avrt.dll` in `bin\` (the one from this package).

Check that it works: open `bin\bink-skip.log`. A normal launch looks like:

```
[0] bink_skip loaded
...
hooks installed, count=0x8 mode=0x2
movie 0x... w=0xF00 h=0x870 frames=0x1C2 loop=0 -> SKIP
movie 0x... w=0xF00 h=0x870 frames=0x1C2 loop=0 -> SKIP
```

`0xF00` = 3840, `0x870` = 2160, `0x1C2` = 450 frames.

## Options (environment variables)

Set them before launching, for example in `cmd`: `set CNF_SKIP_BINK=0` then `launch.cmd`.

| Variable | Values | Default | Effect |
|---|---|---|---|
| `CNF_SKIP_BINK` | `0` / `off` | | Off — every movie plays as before. |
| | `intro` | | Skip only the first 4K non-looping movie (boot stinger); the animated start-screen background plays. |
| | `1` | ✅ | Skip all non-looping 4K movies (boot stinger + start-screen background). |
| | `all` | | Also skip looping movies (menu backgrounds stay dark). |
| `CNF_SKIP_BINK_WIDTH` | number | `3840` | Minimum width of a non-looping movie that gets skipped. |

## Uninstall

Close the game, delete `bin\bink_skip.dll` and restore your previous `bin\avrt.dll` (from the official TrueKeys+DLC package, CNF-truekeys or CNF-Owned-Addon), or simply delete both if you use neither. The log `bin\bink-skip.log` can be deleted too.

## How it works

The title opens its startup movies from memory through `Bink2Scarlett.dll` (RAD Bink 2).

`bink_skip.dll` waits until CNF has mapped the title and bound its imports, then replaces the title's IAT entries for 8 Bink exports (`BinkClose`, `BinkWait`, `BinkShouldSkip`, `BinkDoFrame`, `BinkDoFrameAsyncMulti`, `BinkDoFrameAsyncWait`, `BinkNextFrame`, `BinkGoto`) with wrappers. For a movie that should be skipped, the title's own first decode is allowed through (so the frame buffer has a picture), then the movie is placed on its last frame (`frame_num = last_frame_num = frames`) and the title's own end-of-movie check ends it immediately. Every later call for that movie is answered as finished until `BinkClose`. A watcher re-applies the hooks if CNF re-binds the imports after loading `Bink2Scarlett.dll`.

The idea of skipping the title's Bink movies through its movie functions is the same as in the open-source VIctory / larp projects (`VICTORY_SKIP_BINK`, `LARP_SKIP_INTRO` / `LARP_SKIP_BINK`, GPL-3.0); `bink_skip.c` is an independent C implementation written for this package.

## Notes / troubleshooting

- **Intro still plays?** Make sure `bin\avrt.dll` is the one from this package (hash above), not the original starter or the DLC add-on's file. Then check `bin\bink-skip.log` — it lists every movie the title opens and which one got `SKIP`.
- **DLC not working?** The DLC add-on must be named `avrt_owned.dll` in `bin\` (or the old `cnf_owned_addon.dll`). If you still have the DLC add-on as `AVRT.dll`, rename it.
- **After a CNF or game update** the title's imports or movie layout may change; if so the log will show it (no `hooks installed`, or movies `play` instead of `SKIP`) and the package may need an update.
- Use offline / single-player only. Not affiliated with the CNF developer, the truekeys author, or the CNF-Owned-Addon author. Contains no game files.

## Credits / License

- `avrt.dll` starter: based on the "truekeys starter for CNF" from `CNF-truekeys.zip` (GPL-3.0-or-later), modified to load `avrt_owned.dll` (fallback `cnf_owned_addon.dll`) and `bink_skip.dll`.
- `bink_skip.dll`: original C implementation (GPL-3.0-or-later).
- License: **GPL-3.0-or-later** — see `LICENSE`.

---

### Po polsku (skrót)

`bink_skip.dll` + `avrt.dll` pomijają dwa filmy Bink 2 odtwarzane przy starcie CNF 2.0: intro (4K, 450 klatek) oraz animowane tło ekranu startowego („WYBÓR KONTA”). Skopiuj **oba pliki** do `bin\` (nadpisując `avrt.dll`). DLC add-on trzymaj w `bin\` jako `avrt_owned.dll` (tak nazywa się w oficjalnej paczce „CNF – TrueKeys + DLC FIX”; jeśli masz starszy „CNF Owned Add-on” z plikiem `AVRT.dll`, zmień jego nazwę na `avrt_owned.dll`). Nasz `avrt.dll` sam go załaduje. Cutsceny w grze i filmy TV/telefonu grają normalnie. Wyłączenie: `set CNF_SKIP_BINK=0`. Szczegóły w angielskiej części powyżej.
