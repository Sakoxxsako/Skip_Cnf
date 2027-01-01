// bink_skip.dll - pomija pierwszy film Bink 2 (intro 3840x2160, 450 klatek)
// w GTA VI (game_scarlett_master.exe 1.0.2.1) pod hostem CNF 2.0.
//
// Podmienia wpisy IAT tytulu dla funkcji Bink2Scarlett.dll na wrappery.
// Wrapper przepuszcza pierwsza dekompozycje klatki, potem przestawia film
// na ostatnia klatke (frame_num = last_frame_num = frames), wiec wlasny test
// konca filmu tytulu konczy go od razu; kolejne wywolania (poza BinkClose)
// sa odpowiadane bez wizyty w DLL (wait/next/goto/do_frame -> 0, async -> 1).
//
// Dodatkowo: loguje BinkOpenWithOptions, BinkSetWillLoop i kazdy nowy film,
// a watek-dozorca sprawdza, czy host nie nadpisal naszych wpisow w IAT
// (i w razie potrzeby poprawia je z powrotem).
//
// Sterowanie: CNF_SKIP_BINK = (brak)/"1" -> pomija wszystkie niepetlowe filmy 4K
// (intro + animowane tlo ekranu startowego); "intro" -> tylko pierwszy;
// "0" -> wylaczone; "all" -> takze petlowe tla menu (ekran zostaje ciemny).
// CNF_SKIP_BINK_WIDTH - minimalna szerokosc (domyslnie 3840).
// Log: bin\bink-skip.log.

#include <windows.h>

#define APP_BASE ((BYTE *)0x140000000ULL)

typedef struct Movie {
    unsigned int width;          /* 0x00 */
    unsigned int height;         /* 0x04 */
    unsigned int frames;         /* 0x08 */
    unsigned int frame_num;      /* 0x0C */
    unsigned int last_frame_num; /* 0x10 */
    unsigned int frame_rate;     /* 0x14 */
    unsigned int frame_rate_div; /* 0x18 */
    unsigned int read_error;     /* 0x1C */
    unsigned int open_flags;     /* 0x20 */
} Movie;

#define WILL_LOOP 0x80u

enum { MODE_OFF = 0, MODE_INTRO = 1, MODE_NOTLOOP = 2, MODE_ALL = 3 };
enum { PH_PLAYED = 0, PH_FIRST = 1, PH_STARTED = 2, PH_SETTLED = 3 };

enum { W_CLOSE=0, W_WAIT, W_SHOULD, W_DOFRAME, W_ASYNC_MULTI, W_ASYNC_WAIT, W_NEXT, W_GOTO, W_COUNT };

static void *g_orig[W_COUNT];
static void **g_slot[W_COUNT];
static int   g_mode = MODE_NOTLOOP;
static unsigned g_width = 3840;
static volatile LONG g_skipped = 0;
static ULONGLONG g_t0;

typedef size_t (*fn4)(void *, void *, void *, void *);

static CRITICAL_SECTION g_cs;

typedef struct Seen { void *movie; int phase; unsigned calls; } Seen;
#define MAX_SEEN 64
static Seen g_seen[MAX_SEEN];
static int g_seen_n = 0;

/* ---- log ------------------------------------------------------------------ */
static HANDLE g_log = INVALID_HANDLE_VALUE;
static char g_num[32];
static const char *hx(unsigned long long v) {
    int i = 0, d, on = 0;
    g_num[i++] = '0'; g_num[i++] = 'x';
    for (d = 60; d >= 0; d -= 4) {
        int x = (int)((v >> d) & 15);
        if (x || on || d == 0) { on = 1; g_num[i++] = (char)(x < 10 ? '0' + x : 'A' + x - 10); }
    }
    g_num[i] = 0; return g_num;
}
static void lg(const char *s) { DWORD w; if (g_log != INVALID_HANDLE_VALUE) WriteFile(g_log, s, (DWORD)lstrlenA(s), &w, NULL); }
static void ts(void) {
    unsigned long long v = (unsigned long long)(GetTickCount64() - g_t0);
    char b[32], d[24]; int i = 0, n = 0;
    do { d[n++] = (char)('0' + (v % 10)); v /= 10; } while (v && n < 20);
    b[i++] = '[';
    while (n) b[i++] = d[--n];
    b[i++] = ']'; b[i++] = ' '; b[i] = 0;
    lg(b);
}
static void open_log(HMODULE self) {
    WCHAR p[MAX_PATH + 32]; DWORD n = GetModuleFileNameW(self, p, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    while (n && p[n - 1] != '\\' && p[n - 1] != '/') n--;
    lstrcpyW(p + n, L"bink-skip.log");
    g_log = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}
static const char *NAME[W_COUNT] = {
    "BinkClose", "BinkWait", "BinkShouldSkip", "BinkDoFrame",
    "BinkDoFrameAsyncMulti", "BinkDoFrameAsyncWait", "BinkNextFrame", "BinkGoto"
};

/* ---- movie table ---------------------------------------------------------- */
static int seen_index(void *movie) {
    int i;
    for (i = 0; i < g_seen_n; i++) if (g_seen[i].movie == movie) return i;
    return -1;
}
static void settle(Movie *m) {
    unsigned f = m->frames;
    if (!f) return;
    m->frame_num = f;
    m->last_frame_num = f;
}
static int decide(int w, Movie *m, void **out_orig) {
    int i, skip = 0;
    Seen *s;
    if (!m) { *out_orig = g_orig[w]; return 0; }
    EnterCriticalSection(&g_cs);
    i = seen_index(m);
    if (i < 0 && g_seen_n < MAX_SEEN) {
        int looping = (m->open_flags & WILL_LOOP) != 0;
        unsigned ww = g_width;
        skip = m->frames > 0 && ww > 0;
        if (skip) {
            if (looping) skip = (g_mode == MODE_ALL);
            else skip = (g_mode != MODE_OFF) && (m->width >= ww);
        }
        if (g_mode == MODE_INTRO && skip && g_skipped >= 1) skip = 0;
        if (skip) InterlockedIncrement(&g_skipped);
        i = g_seen_n++;
        g_seen[i].movie = m; g_seen[i].calls = 0;
        g_seen[i].phase = (g_mode == MODE_OFF || !skip) ? PH_PLAYED : PH_FIRST;
        ts(); lg("movie "); lg(hx((unsigned long long)(ULONG_PTR)m));
        lg(" w="); lg(hx(m->width)); lg(" h="); lg(hx(m->height));
        lg(" frames="); lg(hx(m->frames)); lg(" loop="); lg(looping ? "1" : "0");
        lg(" -> "); lg((g_seen[i].phase == PH_FIRST) ? "SKIP\r\n" : "play\r\n");
    }
    if (i < 0) { LeaveCriticalSection(&g_cs); *out_orig = g_orig[w]; return 0; }
    s = &g_seen[i];
    if (s->phase == PH_PLAYED) { *out_orig = g_orig[w]; LeaveCriticalSection(&g_cs); return 0; }
    if (w == W_CLOSE) {
        s->movie = NULL;
        *out_orig = g_orig[w];
        LeaveCriticalSection(&g_cs);
        return 0;
    }
    if (s->phase == PH_FIRST && (w == W_DOFRAME || w == W_ASYNC_MULTI)) {
        *out_orig = g_orig[w]; LeaveCriticalSection(&g_cs); return 0;
    }
    if (s->phase == PH_STARTED && w == W_ASYNC_WAIT) {
        *out_orig = g_orig[w]; LeaveCriticalSection(&g_cs); return 0;
    }
    if (s->phase == PH_FIRST || s->phase == PH_STARTED) {
        s->calls++;
        if (s->calls >= 120) { s->phase = PH_SETTLED; settle(m); ts(); lg("movie settled (no decode asked)\r\n"); }
    }
    if (s->phase == PH_SETTLED) settle(m);
    LeaveCriticalSection(&g_cs);
    *out_orig = NULL;
    return 1;
}
static void decoded(int w, Movie *m, size_t result) {
    int i; Seen *s;
    if (!m) return;
    EnterCriticalSection(&g_cs);
    i = seen_index(m);
    if (i >= 0) {
        s = &g_seen[i];
        if (s->phase == PH_FIRST && w == W_DOFRAME) { s->phase = PH_SETTLED; settle(m); ts(); lg("movie settled (sync decode)\r\n"); }
        else if (s->phase == PH_FIRST && w == W_ASYNC_MULTI) { s->phase = PH_STARTED; ts(); lg("movie first async decode started\r\n"); }
        else if (s->phase == PH_STARTED && w == W_ASYNC_WAIT && result != 0) { s->phase = PH_SETTLED; settle(m); ts(); lg("movie settled (async decode done)\r\n"); }
    }
    LeaveCriticalSection(&g_cs);
}
static size_t skip_value(int w) {
    switch (w) {
    case W_DOFRAME: case W_ASYNC_MULTI: case W_ASYNC_WAIT: return 1;
    default: return 0;
    }
}

#define WRAP(NAME_, IDX_) \
static size_t NAME_(void *m, void *a, void *b, void *c) { \
    void *o = NULL; size_t r; \
    if (decide(IDX_, (Movie *)m, &o)) return skip_value(IDX_); \
    r = ((fn4)o)(m, a, b, c); \
    decoded(IDX_, (Movie *)m, r); \
    return r; \
}
WRAP(w_close, W_CLOSE)
WRAP(w_wait, W_WAIT)
WRAP(w_should, W_SHOULD)
WRAP(w_doframe, W_DOFRAME)
WRAP(w_async_multi, W_ASYNC_MULTI)
WRAP(w_async_wait, W_ASYNC_WAIT)
WRAP(w_next, W_NEXT)
WRAP(w_goto, W_GOTO)

static void *g_wrap[W_COUNT] = {
    (void *)w_close, (void *)w_wait, (void *)w_should, (void *)w_doframe,
    (void *)w_async_multi, (void *)w_async_wait, (void *)w_next, (void *)w_goto
};

/* ---- install hooks in the mapped title's IAT ------------------------------ */
static int readable(const void *p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery(p, &mbi, sizeof mbi) != sizeof mbi) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
    return ((const BYTE *)p + n) <= ((const BYTE *)mbi.BaseAddress + mbi.RegionSize);
}

static void init_from_env(void) {
    char v[32]; DWORD n = GetEnvironmentVariableA("CNF_SKIP_BINK", v, sizeof v);
    g_mode = MODE_NOTLOOP;   /* domyslnie: wszystkie niepetlowe filmy 4K (intro + tlo ekranu startowego) */
    if (n && n < sizeof v) {
        if (!lstrcmpiA(v, "0") || !lstrcmpiA(v, "off")) g_mode = MODE_OFF;
        else if (!lstrcmpiA(v, "intro")) g_mode = MODE_INTRO;
        else if (!lstrcmpiA(v, "all")) g_mode = MODE_ALL;
        else g_mode = MODE_NOTLOOP;   /* "1" i pozostale */
    }
    n = GetEnvironmentVariableA("CNF_SKIP_BINK_WIDTH", v, sizeof v);
    if (n && n < sizeof v) {
        unsigned w = 0; DWORD i = 0;
        for (; i < n && v[i] >= '0' && v[i] <= '9'; i++) w = w * 10 + (unsigned)(v[i] - '0');
        if (i == n && w > 0) g_width = w;
    }
}

/* returns number of slots now pointing at our wrappers; *bound=0 if not bound yet.
   Two passes: first check that every wrapped slot holds a final module address
   (CNF first fills the title's IAT with low thunks, then re-binds it to the real
   Bink2Scarlett.dll at 0x180000000); only when all are final do we patch. */
static int bind_or_patch(int *bound) {
    int count = 0, i, ready = 1;
    ULONGLONG *slots[W_COUNT]; int nslots = 0, seen_k[W_COUNT];
    *bound = 0;
    if (!readable(APP_BASE, 0x400) || *(unsigned short *)APP_BASE != 0x5A4D) return 0;
    DWORD lfanew = *(DWORD *)(APP_BASE + 0x3C);
    if (lfanew >= 0x1000 || !readable(APP_BASE + lfanew, sizeof(IMAGE_NT_HEADERS64))) return 0;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(APP_BASE + lfanew);
    if (nt->Signature != 0x00004550) return 0;
    DWORD imp_rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    DWORD imp_sz  = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size;
    if (!imp_rva || !readable(APP_BASE + imp_rva, 20)) return 0;
    IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(APP_BASE + imp_rva);
    DWORD limit = imp_sz ? imp_sz : 0x4000;
    for (; (BYTE *)d < APP_BASE + imp_rva + limit && readable(d, 20); d++) {
        const char *dll;
        ULONGLONG *oft, *ft;
        DWORD j;
        int k;
        if (!d->Name && !d->FirstThunk) break;
        if (!d->Name) continue;
        dll = (const char *)(APP_BASE + d->Name);
        if (!readable(dll, 16)) continue;
        if (lstrcmpiA(dll, "Bink2Scarlett.dll") != 0) continue;
        oft = (ULONGLONG *)(APP_BASE + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        ft  = (ULONGLONG *)(APP_BASE + d->FirstThunk);
        if (!readable(oft, 8) || !readable(ft, 8)) return 0;
        for (j = 0; j < 1024; j++) {
            ULONGLONG v;
            const char *fn;
            if (!readable(oft + j, 8) || !readable(ft + j, 8)) break;
            v = oft[j];
            if (!v) break;
            if (v >> 63) continue;
            fn = (const char *)(APP_BASE + (DWORD)v + 2);
            if (!readable(fn, 2)) continue;
            for (k = 0; k < W_COUNT; k++) {
                if (lstrcmpA(fn, NAME[k]) == 0) {
                    ULONGLONG sv = ft[j];
                    if (nslots < W_COUNT) { slots[nslots] = &ft[j]; seen_k[nslots] = k; nslots++; }
                    if (sv == (ULONGLONG)(ULONG_PTR)g_wrap[k]) { count++; }
                    else if (sv < 0x100000000ULL) { ready = 0; }  /* zero or a CNF thunk: not final yet */
                    break;
                }
            }
        }
        break;
    }
    if (nslots == 0 || !ready) return 0;
    for (i = 0; i < nslots; i++) {
        void **slot = (void **)slots[i];
        int k = seen_k[i];
        ULONGLONG cur = (ULONGLONG)(ULONG_PTR)*slot;
        if (g_slot[k] == 0) g_slot[k] = slot;
        if (cur == (ULONGLONG)(ULONG_PTR)g_wrap[k]) continue;
        {
            DWORD old = 0;
            int first = (g_orig[k] == 0);
            if (VirtualProtect(slot, sizeof(void *), PAGE_EXECUTE_READWRITE, &old)) {
                if (first) g_orig[k] = (void *)(ULONG_PTR)cur;
                *slot = g_wrap[k];
                VirtualProtect(slot, sizeof(void *), old, &old);
                if (first) {
                    ts(); lg("hook "); lg(NAME[k]); lg(" orig="); lg(hx((unsigned long long)(ULONG_PTR)g_orig[k])); lg(" slot="); lg(hx((unsigned long long)(ULONG_PTR)slot)); lg("\r\n");
                } else {
                    ts(); lg("slot changed for "); lg(NAME[k]); lg(" now="); lg(hx(cur)); lg(" -> repatched\r\n");
                }
            } else if (!first) {
                ts(); lg("slot changed for "); lg(NAME[k]); lg(" -> repatch FAILED\r\n");
            }
        }
    }
    *bound = 1;
    return count;
}

static DWORD WINAPI install_thread(void *arg) {
    (void)arg;
    int tries, bound = 0, count, logged = 0;
    for (tries = 0; tries < 60000; tries++) {
        bound = 0;
        count = bind_or_patch(&bound);
        if (bound && count >= 8) {
            if (!logged) {
                ts(); lg("hooks installed, count="); lg(hx((unsigned long long)count));
                lg(" mode="); lg(hx((unsigned long long)g_mode)); lg("\r\n");
                logged = 1;
            }
        }
        if (logged && (tries % 100) == 99) {   /* co ~1 s sprawdzaj, czy host nie nadpisal */
            int b2 = 0, c2 = bind_or_patch(&b2);
            if (b2 && c2 < 8) { ts(); lg("watcher: only "); lg(hx((unsigned long long)c2)); lg(" of our hooks present\r\n"); }
        }
        Sleep(10);
    }
    if (!logged) { ts(); lg("timeout: no hooks installed\r\n"); }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, LPVOID r) {
    (void)r;
    if (why == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        InitializeCriticalSection(&g_cs);
        g_t0 = GetTickCount64();
        open_log(self);
        init_from_env();
        ts(); lg("bink_skip loaded\r\n");
        /* Zawsze instalujemy hooki: w trybie 0 (OFF) tylko loguja, nic nie pomijaja. */
        {
            HANDLE t = CreateThread(NULL, 0, install_thread, NULL, 0, NULL);
            if (t) CloseHandle(t);
        }
    }
    return TRUE;
}
