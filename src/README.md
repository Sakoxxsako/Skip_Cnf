# Sources

License: GPL-3.0-or-later (see `../LICENSE`).

## `bink_skip.c` → `bink_skip.dll`

Original C implementation (no external dependencies beyond `kernel32`).

Build with MinGW-w64 (x86_64):

```
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -shared -s -static-libgcc \
    -o bink_skip.dll bink_skip.c -lkernel32
```

Tested with GCC 16.2 (w64devkit). The module has no exports; it starts a thread
in `DllMain` that waits for the title image at `0x140000000`, waits until CNF
has bound the title's imports to the real `Bink2Scarlett.dll` addresses
(`0x18000xxxx`), patches the 8 Bink IAT slots and then re-checks them once a
second. See the comment at the top of `bink_skip.c` for modes and behaviour.

## `starter_cnf.c` → `avrt.dll`

Based on the "truekeys starter for CNF" (`starter.c` from `CNF-truekeys.zip`,
GPL-3.0-or-later). The only functional change is at the start of `start()`:

```c
if (!LoadLibraryW(L"avrt_owned.dll")) LoadLibraryW(L"cnf_owned_addon.dll");
LoadLibraryW(L"bink_skip.dll");
```

so the starter also loads the DLC add-on (if present — `avrt_owned.dll`, the
name used by the official "CNF – TrueKeys + DLC FIX" package, with fallback
to the older `cnf_owned_addon.dll` name) and the intro skipper from `bin\`.
The released `avrt.dll` is the original starter binary with a small entry
trampoline that does the same `LoadLibraryW` calls (registers `rcx/rdx/r8/r9`
are preserved) before the original prologue; the behaviour is the same as the
source above.

Upstream build line (from `CNF-truekeys.zip/quellcode/build.sh`):

```
x86_64-w64-mingw32-windres avrt.rc -O coff -o avrt.res && \
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -mno-stack-arg-probe -fno-stack-protector \
    -fno-tree-loop-distribute-patterns -nostdlib -shared -Wl,-e,start \
    -Wl,--dynamicbase,--nxcompat,--high-entropy-va -s \
    -o avrt.dll starter_cnf.c mem.c avrt.res -lkernel32
```

(`mem.c` and `avrt.rc` come from `CNF-truekeys.zip/quellcode/` and are not
duplicated here.)
