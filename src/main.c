#define COBJMACROS
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <locale.h>
#include <zlib.h>
#include <lzma.h>
#include "app.h"
#include "gfx.h"

#define TIMER_FRAME 1
#define TIMER_COLLECT 2
#define TIMER_CLOSE 3
#define WM_SHOWME (WM_APP + 1)
#define WM_JOBDONE (WM_APP + 2)
#define WM_NEEDPASS (WM_APP + 3)
#define WM_POLDONE (WM_APP + 4)
#define WM_PACKDONE (WM_APP + 5)
#define COPY_ZIP 0x5A49

Job J;
static HINSTANCE hinst;
static HWND mainWnd, jobWnd, collWnd;
static int scale = 1, cliMode;
static wchar_t iniPath[MAX_PATH], exePath[MAX_PATH];
static HANDLE cout;
static LARGE_INTEGER qpf, qp0;
static double lastT;

typedef struct { HDC dc; HBITMAP bmp; uint32_t *px; int w, h; } Fb;
static Fb fbMain, fbJob;

static CRITICAL_SECTION logCs;
static wchar_t logs[64][200]; static int nlogs;

static wchar_t jobPath[1040];
static wchar_t **zipPaths; static int nzip, capzip;
static HANDLE passEv;
static char passUtf8[512];
static int jobErr;

static double now_s(void) { LARGE_INTEGER c; QueryPerformanceCounter(&c); return (double)(c.QuadPart - qp0.QuadPart) / qpf.QuadPart; }

void log_add(const wchar_t *tag, const wchar_t *fmt, ...) {
    wchar_t b[180]; va_list ap; va_start(ap, fmt); vswprintf(b, 180, fmt, ap); va_end(ap);
    EnterCriticalSection(&logCs);
    if (nlogs == 64) { memmove(logs[0], logs[1], sizeof logs[0] * 63); nlogs--; }
    swprintf(logs[nlogs++], 200, L"[%ls] %ls", tag, b);
    LeaveCriticalSection(&logCs);
}
int log_count(void) { return nlogs; }
const wchar_t *log_line(int i) { return i >= 0 && i < nlogs ? logs[i] : L""; }

static void cprint(const wchar_t *fmt, ...) {
    wchar_t b[2048]; va_list ap; va_start(ap, fmt); int n = vswprintf(b, 2048, fmt, ap); va_end(ap);
    if (n <= 0 || !cout) return;
    char u[8192]; int k = WideCharToMultiByte(CP_UTF8, 0, b, n, u, sizeof u, NULL, NULL);
    DWORD wr; WriteFile(cout, u, k, &wr, NULL);
}
static void cli_attach(void) {
    cliMode = 1;
    cout = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!cout || cout == INVALID_HANDLE_VALUE || GetFileType(cout) == FILE_TYPE_UNKNOWN) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) cout = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    }
}

static int geti(const wchar_t *k, int def) { return GetPrivateProfileIntW(L"pixpack", k, def, iniPath); }
static void puti(const wchar_t *k, int v) { wchar_t s[16]; swprintf(s, 16, L"%d", v); WritePrivateProfileStringW(L"pixpack", k, s, iniPath); }
static void load_settings(void) {
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    wcscpy(iniPath, exePath);
    wchar_t *d = wcsrchr(iniPath, L'.'); if (d) wcscpy(d, L".ini");
    HANDLE t = CreateFileW(iniPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, 0, NULL);
    if (t == INVALID_HANDLE_VALUE) {
        wchar_t ad[MAX_PATH];
        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, ad))) {
            swprintf(iniPath, MAX_PATH, L"%ls\\PixPack", ad); CreateDirectoryW(iniPath, NULL);
            wcscat(iniPath, L"\\PixPack.ini");
        }
    } else CloseHandle(t);
    LANGID ui = GetUserDefaultUILanguage();
    int defLang = PRIMARYLANGID(ui) == LANG_RUSSIAN || PRIMARYLANGID(ui) == LANG_UKRAINIAN || PRIMARYLANGID(ui) == LANG_BELARUSIAN ? 0 : PRIMARYLANGID(ui) == LANG_CHINESE ? 2 : 1;
    A.lang = geti(L"lang", defLang); if (A.lang < 0 || A.lang > 2) A.lang = 0;
    A.sound = geti(L"sound", 1);
    A.mode = geti(L"mode", MODE_SMART); if (A.mode < 0 || A.mode > 2) A.mode = 0;
    A.select = geti(L"select", 1);
    A.recycle = geti(L"recycle", 0);
    A.zipMenu = geti(L"zipmenu", 1);
    A.firstDone = geti(L"registered", 0);
    A.packLevel = geti(L"packlevel", 6); if (A.packLevel < 0 || A.packLevel > 9) A.packLevel = 6;
    wchar_t off[600], cus[600];
    GetPrivateProfileStringW(L"pixpack", L"off", L"", off, 600, iniPath);
    GetPrivateProfileStringW(L"pixpack", L"custom", L"", cus, 600, iniPath);
    ext_load(off, cus);
}
void plat_save_settings(void) {
    puti(L"lang", A.lang); puti(L"sound", A.sound); puti(L"mode", A.mode); puti(L"select", A.select);
    puti(L"packfmt", A.packFmt); puti(L"packlevel", A.packLevel); puti(L"recycle", A.recycle); puti(L"zipmenu", A.zipMenu); puti(L"registered", A.firstDone);
    wchar_t off[600], cus[600]; ext_lists(off, cus, 600);
    WritePrivateProfileStringW(L"pixpack", L"off", off, iniPath);
    WritePrivateProfileStringW(L"pixpack", L"custom", cus, iniPath);
}

static BYTE wavOk[44 + 22050], wavErr[44 + 22050], wavTick[44 + 4000];
static void wav_hdr(BYTE *w, int len) {
    memcpy(w, "RIFF", 4); *(DWORD *)(w + 4) = 36 + len; memcpy(w + 8, "WAVEfmt ", 8);
    *(DWORD *)(w + 16) = 16; *(WORD *)(w + 20) = 1; *(WORD *)(w + 22) = 1; *(DWORD *)(w + 24) = 22050; *(DWORD *)(w + 28) = 22050;
    *(WORD *)(w + 32) = 1; *(WORD *)(w + 34) = 8; memcpy(w + 36, "data", 4); *(DWORD *)(w + 40) = len;
}
static void synth(BYTE *w, int cap, const float *notes, int n, float dur) {
    int rate = 22050, len = 0;
    BYTE *d = w + 44;
    for (int k = 0; k < n; k++) {
        int ns = (int)(rate * dur);
        for (int i = 0; i < ns && len < cap; i++, len++) {
            float t = (float)i / rate, env = 1.0f - (float)i / ns;
            int sq = fmodf(t * notes[k], 1.0f) < 0.5f ? 1 : -1;
            d[len] = (BYTE)(128 + sq * 30 * env * env);
        }
    }
    wav_hdr(w, len);
}
void plat_beep(int kind) {
    if (!A.sound || cliMode) return;
    PlaySoundW((LPCWSTR)(kind == 1 ? wavOk : kind == 3 ? wavTick : wavErr), NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

static void fb_make(Fb *f, int w, int h) {
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB}};
    f->dc = CreateCompatibleDC(NULL);
    f->bmp = CreateDIBSection(f->dc, &bi, DIB_RGB_COLORS, (void **)&f->px, NULL, 0);
    SelectObject(f->dc, f->bmp);
    f->w = w; f->h = h;
}
static void fb_blit(HWND h, Fb *f) {
    HDC dc = GetDC(h);
    if (scale == 1) BitBlt(dc, 0, 0, f->w, f->h, f->dc, 0, 0, SRCCOPY);
    else { SetStretchBltMode(dc, COLORONCOLOR); StretchBlt(dc, 0, 0, f->w * scale, f->h * scale, f->dc, 0, 0, f->w, f->h, SRCCOPY); }
    ReleaseDC(h, dc);
}

void plat_refresh_assoc(void) {
    A.nOk = assoc_check(exePath);
    A.nOn = 0; for (int i = 0; i < NX; i++) A.nOn += X[i].on;
    A.pol = assoc_policy_state(exePath);
}
static int polRemove;
static DWORD WINAPI pol_thread(void *p) {
    int r = assoc_policy_run(mainWnd, exePath, polRemove);
    PostMessageW(mainWnd, WM_POLDONE, (WPARAM)(INT_PTR)r, polRemove);
    return 0;
}
static void pol_start(int remove) {
    if (A.polBusy) return;
    A.polBusy = 1; polRemove = remove;
    ui_set_status(ST_WARN, L"%ls", T(S_ST_UAC));
    CloseHandle(CreateThread(NULL, 0, pol_thread, NULL, 0, NULL));
}
void plat_open_settings(void) { assoc_open_settings(); }
void plat_make_default(void) {
    assoc_register(exePath);
    if (A.zipMenu) assoc_zipmenu(exePath, 1);
    A.firstDone = 1; plat_save_settings();
    plat_refresh_assoc();
    if (A.pol == POL_FOREIGN) { ui_set_status(ST_ERR, L"%ls", T(S_ST_POL_FOREIGN)); assoc_open_settings(); return; }
    if (A.nOn == 0) return;
    pol_start(0);
}
void plat_unregister(void) {
    assoc_unregister(); assoc_zipmenu(exePath, 0);
    A.firstDone = 0; plat_save_settings();
    plat_refresh_assoc();
    ui_set_status(ST_INFO, L"%ls", T(S_ST_UNREG));
    if (A.pol == POL_OURS || A.pol == POL_STALE) pol_start(1);
}
void plat_ext_changed(void) {
    plat_save_settings();
    if (A.firstDone) assoc_register(exePath);
    plat_refresh_assoc();
}
static void select_in_explorer(const wchar_t *items, int n);
PItem *PK;
int NPK;
static CRITICAL_SECTION packCs;
static HANDLE sizeEv;
static int pkId;
static wchar_t packOut[1040];

void plat_pack_lock(int on) { if (on) EnterCriticalSection(&packCs); else LeaveCriticalSection(&packCs); }
static int64_t tree_size(const wchar_t *p, int depth) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) return 0;
    if (!(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return ((int64_t)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    if ((fa.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || depth > 64) return 0;
    wchar_t *pat = malloc(sizeof(wchar_t) * 1100); swprintf(pat, 1100, L"%ls\\*", p);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); int64_t t = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { swprintf(pat, 1100, L"%ls\\%ls", p, fd.cFileName); t += tree_size(pat, depth + 1); }
            else t += ((int64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    free(pat);
    return t;
}
static DWORD WINAPI size_thread(void *u) {
    for (;;) {
        WaitForSingleObject(sizeEv, INFINITE);
        for (;;) {
            wchar_t p[1040]; int id = -1;
            EnterCriticalSection(&packCs);
            for (int i = 0; i < NPK; i++) if (PK[i].size < 0) { wcscpy(p, PK[i].path); id = PK[i].id; break; }
            LeaveCriticalSection(&packCs);
            if (id < 0) break;
            int64_t s = tree_size(p, 0);
            EnterCriticalSection(&packCs);
            for (int i = 0; i < NPK; i++) if (PK[i].id == id) PK[i].size = s;
            LeaveCriticalSection(&packCs);
            plat_pack_refresh();
        }
    }
    return 0;
}
#define SAMPLE_MAX (4 << 20)
static HANDLE estEv;
static volatile LONG estGen, sampleGen = -1;
static unsigned char *sample; static size_t sampleLen;
static int64_t sampleFiles, sampleNameBytes;
static double estRatio[2][10]; static LONG estRatioGen[2][10];
static volatile int estWantFmt = -1, estWantLevel = -1;
static double estScale = 1;
static int64_t lastSig = -1;

typedef struct { wchar_t *p; int64_t size; } SFile;
static SFile *sfiles; static int nsf, capsf;
static void sample_file(const wchar_t *p, int64_t fsize, size_t want) {
    if (sampleLen >= SAMPLE_MAX || !want) return;
    if ((int64_t)want > fsize) want = (size_t)fsize;
    if (want > SAMPLE_MAX - sampleLen) want = SAMPLE_MAX - sampleLen;
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    if (fsize > (int64_t)want * 2) { LARGE_INTEGER o; o.QuadPart = fsize / 2 - (int64_t)want / 2; SetFilePointerEx(f, o, NULL, FILE_BEGIN); }
    DWORD got = 0;
    if (ReadFile(f, sample + sampleLen, (DWORD)want, &got, NULL)) sampleLen += got;
    CloseHandle(f);
}
static void sample_walk(const wchar_t *p, int depth) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (sampleGen != -2 || !GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) return;
    const wchar_t *b = wcsrchr(p, L'\\');
    sampleNameBytes += b ? wcslen(b) : wcslen(p);
    sampleFiles++;
    if (!(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        if (nsf == capsf) { if (capsf >= 200000) return; capsf = capsf ? capsf * 2 : 1024; sfiles = realloc(sfiles, sizeof(SFile) * capsf); }
        sfiles[nsf].p = _wcsdup(p); sfiles[nsf].size = ((int64_t)fa.nFileSizeHigh << 32) | fa.nFileSizeLow; nsf++;
        return;
    }
    if ((fa.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || depth > 64) return;
    wchar_t *pat = malloc(sizeof(wchar_t) * 1100); swprintf(pat, 1100, L"%ls\\*", p);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            swprintf(pat, 1100, L"%ls\\%ls", p, fd.cFileName);
            sample_walk(pat, depth + 1);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    free(pat);
}
static void sample_build(wchar_t paths[][1040], int n) {
    for (int i = 0; i < nsf; i++) free(sfiles[i].p);
    nsf = 0;
    for (int i = 0; i < n && sampleGen == -2; i++) sample_walk(paths[i], 0);
    int64_t total = 0;
    for (int i = 0; i < nsf; i++) total += sfiles[i].size;
    if (total <= 0) return;
    double scale = total <= SAMPLE_MAX ? 1.0 : (double)SAMPLE_MAX / total;
    double carry = 0;
    for (int i = 0; i < nsf && sampleLen < SAMPLE_MAX && sampleGen == -2; i++) {
        double want = sfiles[i].size * scale + carry;
        size_t w = (size_t)want;
        if (w < 512 && sfiles[i].size > 0) { carry = want; continue; }
        carry = want - w;
        sample_file(sfiles[i].p, sfiles[i].size, w);
    }
}
static double sample_ratio(int fmt, int level) {
    if (!sampleLen) return 1;
    if (!level) return 1;
    size_t cap = sampleLen + sampleLen / 8 + 4096, outLen = cap;
    unsigned char *out = malloc(cap);
    double r = 1;
    if (fmt == FMT_ZIP) {
        uLongf ol = (uLongf)cap;
        if (compress2(out, &ol, sample, (uLong)sampleLen, level) == Z_OK) r = (double)ol / sampleLen;
    } else {
        size_t pos = 0;
        if (lzma_easy_buffer_encode((uint32_t)level, LZMA_CHECK_CRC32, NULL, sample, sampleLen, out, &pos, outLen) == LZMA_OK) r = (double)pos / sampleLen;
    }
    free(out);
    return r > 1.0 ? 1.0 : r;
}
static DWORD WINAPI est_thread(void *u) {
    sample = malloc(SAMPLE_MAX);
    for (;;) {
        WaitForSingleObject(estEv, INFINITE);
        for (;;) {
            LONG g = estGen;
            if (sampleGen != g) {
                static wchar_t paths[64][1040]; int n = 0, nall;
                int64_t total;
                EnterCriticalSection(&packCs);
                nall = NPK; total = 0;
                for (int i = 0; i < NPK; i++) total += PK[i].size > 0 ? PK[i].size : 0;
                for (int i = 0; i < NPK && n < 64; i++) wcscpy(paths[n++], PK[NPK <= 64 ? i : (int)((int64_t)i * NPK / 64)].path);
                LeaveCriticalSection(&packCs);
                (void)total;
                estScale = n ? (double)nall / n : 1;
                sampleGen = -2; sampleLen = 0; sampleFiles = 0; sampleNameBytes = 0;
                sample_build(paths, n);
                if (sampleGen != -2 || estGen != g) { sampleGen = -1; continue; }
                sampleGen = g;
            }
            int f = estWantFmt, l = estWantLevel;
            if (f < 0 || l < 0 || estRatioGen[f][l] == g) break;
            double r = sample_ratio(f, l);
            if (estGen != g) continue;
            estRatio[f][l] = r; estRatioGen[f][l] = g;
        }
    }
    return 0;
}
static int demoMode;
int plat_pack_estimate(int64_t *bytes) {
    if (demoMode) { if (!NPK) return 0; *bytes = (int64_t)(A.packTotal * (A.packLevel == 0 ? 1.0 : A.packLevel <= 7 ? 0.64 : 0.57)); return 1; }
    int f = A.packFmt, l = A.packLevel;
    LONG g = estGen;
    *bytes = 0;
    if (A.packPending || !NPK) return 0;
    if (estRatioGen[f][l] == g && sampleGen == g) {
        double files = sampleFiles * estScale, names = sampleNameBytes * estScale;
        double est = A.packTotal * estRatio[f][l] + (f == FMT_ZIP ? files * 110 + names * 2 : files * 24 + names * 2) + 256;
        *bytes = (int64_t)est;
        return 1;
    }
    estWantFmt = f; estWantLevel = l;
    SetEvent(estEv);
    return 0;
}

void plat_pack_refresh(void) {
    static wchar_t **ptrs;
    if (!ptrs) ptrs = malloc(sizeof(wchar_t *) * MAXPK);
    EnterCriticalSection(&packCs);
    int64_t t = 0; int pend = 0;
    for (int i = 0; i < NPK; i++) { ptrs[i] = PK[i].path; if (PK[i].size < 0) pend++; else t += PK[i].size; }
    A.packTotal = t; A.packPending = pend;
    int64_t sig = t * 1315423911LL + NPK * 2654435761LL + pend;
    for (int i = 0; i < NPK; i++) sig = sig * 31 + PK[i].id;
    if (sig != lastSig) { lastSig = sig; InterlockedIncrement(&estGen); }
    ex_auto_name(ptrs, NPK, A.packAuto, 96);
    if (!A.packDirCustom) {
        if (NPK) { wcscpy(A.packDir, PK[0].path); size_t l = wcslen(A.packDir); while (l > 3 && A.packDir[l - 1] == L'\\') A.packDir[--l] = 0; wchar_t *s = wcsrchr(A.packDir, L'\\'); if (s) { if (s - A.packDir == 2) s[1] = 0; else *s = 0; } }
        else A.packDir[0] = 0;
    }
    LeaveCriticalSection(&packCs);
}
static int pack_add(const wchar_t *p) {
    wchar_t full[1040];
    if (!GetFullPathNameW(p, 1040, full, NULL)) return 0;
    size_t l = wcslen(full); while (l > 3 && full[l - 1] == L'\\') full[--l] = 0;
    DWORD at = GetFileAttributesW(full);
    if (at == INVALID_FILE_ATTRIBUTES) return 0;
    EnterCriticalSection(&packCs);
    int r = 0;
    for (int i = 0; i < NPK; i++) if (!_wcsicmp(PK[i].path, full)) { LeaveCriticalSection(&packCs); return 0; }
    if (NPK < MAXPK) { wcscpy(PK[NPK].path, full); PK[NPK].dir = !!(at & FILE_ATTRIBUTE_DIRECTORY); PK[NPK].size = -1; PK[NPK].id = ++pkId; NPK++; r = 1; }
    else r = -1;
    LeaveCriticalSection(&packCs);
    return r;
}
static void pack_added(int n, int full) {
    if (n) { SetEvent(sizeEv); plat_beep(3); }
    if (full) ui_set_status(ST_WARN, L"%ls", T(S_ST_PACK_LIMIT));
    plat_pack_refresh();
}
void plat_pack_remove(int i) {
    if (A.packBusy) return;
    EnterCriticalSection(&packCs);
    if (i >= 0 && i < NPK) { memmove(&PK[i], &PK[i + 1], sizeof(PItem) * (NPK - i - 1)); NPK--; }
    LeaveCriticalSection(&packCs);
    plat_pack_refresh();
}
void plat_pack_clear(void) {
    if (A.packBusy) return;
    EnterCriticalSection(&packCs); NPK = 0; LeaveCriticalSection(&packCs);
    A.packName[0] = 0; A.packDirCustom = 0;
    plat_pack_refresh();
}
void plat_pack_pick_files(void) {
    if (A.packBusy) return;
    IFileOpenDialog *d;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d))) return;
    IFileOpenDialog_SetOptions(d, FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    int n = 0, full = 0;
    if (SUCCEEDED(IFileOpenDialog_Show(d, mainWnd))) {
        IShellItemArray *arr;
        if (SUCCEEDED(IFileOpenDialog_GetResults(d, &arr))) {
            DWORD c = 0; IShellItemArray_GetCount(arr, &c);
            for (DWORD i = 0; i < c; i++) {
                IShellItem *it; PWSTR p;
                if (SUCCEEDED(IShellItemArray_GetItemAt(arr, i, &it))) {
                    if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) { int r = pack_add(p); n += r > 0; full |= r < 0; CoTaskMemFree(p); }
                    IShellItem_Release(it);
                }
            }
            IShellItemArray_Release(arr);
        }
    }
    IFileOpenDialog_Release(d);
    pack_added(n, full);
}
void plat_pack_pick_dir(void) {
    if (A.packBusy) return;
    IFileOpenDialog *d;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d))) return;
    IFileOpenDialog_SetOptions(d, FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    if (SUCCEEDED(IFileOpenDialog_Show(d, mainWnd))) {
        IShellItem *it; PWSTR p;
        if (SUCCEEDED(IFileOpenDialog_GetResult(d, &it))) {
            if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) { wcsncpy(A.packDir, p, 1039); A.packDir[1039] = 0; A.packDirCustom = 1; CoTaskMemFree(p); }
            IShellItem_Release(it);
        }
    }
    IFileOpenDialog_Release(d);
    plat_pack_refresh();
}
static DWORD WINAPI pack_thread(void *u) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    wchar_t **ptrs = malloc(sizeof(wchar_t *) * MAXPK); PItem *copy = malloc(sizeof(PItem) * MAXPK);
    EnterCriticalSection(&packCs);
    int n = NPK; memcpy(copy, PK, sizeof(PItem) * n);
    LeaveCriticalSection(&packCs);
    for (int i = 0; i < n; i++) ptrs[i] = copy[i].path;
    wchar_t name[96];
    wcscpy(name, A.packName[0] ? A.packName : A.packAuto);
    int r = ex_pack(ptrs, n, A.packDir, name, A.packFmt, A.packLevel, packOut, 1040);
    free(ptrs); free(copy);
    PostMessageW(mainWnd, WM_PACKDONE, (WPARAM)r, 0);
    if (!r && A.select) select_in_explorer(packOut, 1);
    CoUninitialize();
    return 0;
}
void plat_pack_build(void) {
    if (A.packBusy) return;
    if (!NPK) { ui_set_status(ST_WARN, L"%ls", T(S_ST_PACK_EMPTY)); plat_beep(2); return; }
    plat_pack_refresh();
    int l = (int)wcslen(A.packName);
    while (l > 0 && (A.packName[l - 1] == L' ' || A.packName[l - 1] == L'.')) A.packName[--l] = 0;
    memset((void *)&J, 0, sizeof J);
    J.kind = JOB_ZIP; J.state = PS_RUN; J.t0 = now_s();
    A.packBusy = 1;
    CloseHandle(CreateThread(NULL, 0, pack_thread, NULL, 0, NULL));
}
void plat_pack_cancel(void) { if (A.packBusy) J.cancel = 1; }
int plat_clip_text(wchar_t *out, int max) {
    int n = 0; out[0] = 0;
    if (!OpenClipboard(mainWnd)) return 0;
    HANDLE d = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *s = d ? GlobalLock(d) : NULL;
    for (; s && *s && n < max - 1; s++) if (*s >= 32) out[n++] = *s;
    out[n] = 0;
    if (d) GlobalUnlock(d);
    CloseClipboard();
    return n;
}

void plat_set_zipmenu(int on) { A.zipMenu = on; assoc_zipmenu(exePath, on); plat_save_settings(); }
void plat_minimize(void) { ShowWindow(mainWnd, SW_MINIMIZE); }
void plat_close(void) { if (mainWnd) DestroyWindow(mainWnd); }

static void select_in_explorer(const wchar_t *items, int n) {
    if (n <= 0) return;
    wchar_t dir[1040]; wcscpy(dir, items);
    wchar_t *s = wcsrchr(dir, L'\\'); if (!s) return; *s = 0;
    if (wcslen(dir) == 2) wcscat(dir, L"\\");
    PIDLIST_ABSOLUTE pf = NULL;
    if (FAILED(SHParseDisplayName(dir, NULL, &pf, 0, NULL))) return;
    PIDLIST_ABSOLUTE full[64]; PCUITEMID_CHILD ch[64]; int k = 0;
    for (int i = 0; i < n && k < 64; i++)
        if (SUCCEEDED(SHParseDisplayName(items + (size_t)i * 1040, NULL, &full[k], 0, NULL))) { ch[k] = ILFindLastID(full[k]); k++; }
    if (k) SHOpenFolderAndSelectItems(pf, k, ch, 0);
    for (int i = 0; i < k; i++) CoTaskMemFree(full[i]);
    CoTaskMemFree(pf);
}

static const char *ask_pass(void) {
    if (cliMode) {
        static char env[256];
        DWORD n = GetEnvironmentVariableA("PIXPACK_PASS", env, sizeof env);
        return n && n < sizeof env && J.passWrong == 0 ? env : NULL;
    }
    J.state = PS_PASS; J.passLen = 0; J.pass[0] = 0;
    PostMessageW(jobWnd, WM_NEEDPASS, 0, 0);
    WaitForSingleObject(passEv, INFINITE);
    if (J.cancel || J.state != PS_RUN) return NULL;
    return passUtf8;
}
void plat_pass_submit(int ok) {
    if (J.state != PS_PASS) return;
    if (ok && J.passLen) { WideCharToMultiByte(CP_UTF8, 0, J.pass, -1, passUtf8, sizeof passUtf8, NULL, NULL); J.state = PS_RUN; }
    else { J.cancel = 1; J.state = PS_RUN; }
    SecureZeroMemory(J.pass, sizeof J.pass); J.passLen = 0;
    SetEvent(passEv);
}
void plat_job_close(void) {
    if (J.state == PS_RUN) { J.cancel = 1; return; }
    if (J.state == PS_PASS) { plat_pass_submit(0); return; }
    if (J.closeAt == 0 || J.closeAt > now_s()) J.closeAt = now_s();
}

static wchar_t *selList; static int nSel;
static DWORD WINAPI job_thread(void *p) {
    (void)p;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    int r;
    if (J.kind == JOB_EXTRACT) r = ex_extract(jobPath, A.mode, selList, 64, &nSel);
    else { r = ex_zip(zipPaths, nzip, selList, 1040); nSel = r ? 0 : 1; }
    SecureZeroMemory(passUtf8, sizeof passUtf8);
    if (jobWnd) PostMessageW(jobWnd, WM_JOBDONE, (WPARAM)r, 0);
    else jobErr = r;
    if (!r && jobWnd && A.select) select_in_explorer(selList, nSel);
    CoUninitialize();
    return (DWORD)r;
}

static void place_job_window(int *x, int *y) {
    POINT c; GetCursorPos(&c);
    HMONITOR m = MonitorFromPoint(c, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {sizeof mi}; GetMonitorInfoW(m, &mi);
    int w = PW_W * scale, h = PW_H * scale, k = 0;
    HWND o = NULL;
    while ((o = FindWindowExW(NULL, o, L"PixPackJob", NULL)) && k < 6) k++;
    *x = mi.rcWork.right - w - 16 * scale;
    *y = mi.rcWork.bottom - (h + 10 * scale) * (k + 1) - 6 * scale;
    if (*y < mi.rcWork.top) *y = mi.rcWork.top + 10;
}

static LRESULT CALLBACK job_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_NCHITTEST: {
        POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(h, &p);
        return pw_hit(p.x / scale, p.y / scale) ? HTCLIENT : HTCAPTION;
    }
    case WM_SETCURSOR:
        SetCursor(LoadCursor(NULL, LOWORD(l) == HTCLIENT ? IDC_HAND : IDC_ARROW)); return TRUE;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT te = {sizeof te, TME_LEAVE, h, 0}; TrackMouseEvent(&te);
        pw_mouse_move(GET_X_LPARAM(l) / scale, GET_Y_LPARAM(l) / scale); return 0;
    }
    case WM_MOUSELEAVE: case WM_NCMOUSEMOVE: pw_mouse_move(-100, -100); return DefWindowProcW(h, m, w, l);
    case WM_LBUTTONUP: pw_mouse_up(GET_X_LPARAM(l) / scale, GET_Y_LPARAM(l) / scale); return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) plat_job_close();
        else if (w == VK_RETURN && J.state == PS_PASS) plat_pass_submit(1);
        else if (w == VK_RETURN && J.state >= PS_DONE) plat_job_close();
        return 0;
    case WM_CHAR:
        if (J.state == PS_PASS) {
            if (w == 8) { if (J.passLen) J.pass[--J.passLen] = 0; }
            else if (w == 22 && OpenClipboard(h)) {
                HANDLE d = GetClipboardData(CF_UNICODETEXT);
                const wchar_t *s = d ? GlobalLock(d) : NULL;
                for (; s && *s && J.passLen < 120; s++) if (*s >= 32) J.pass[J.passLen++] = *s;
                J.pass[J.passLen] = 0;
                if (d) GlobalUnlock(d);
                CloseClipboard();
            }
            else if (w >= 32 && J.passLen < 120) { J.pass[J.passLen++] = (wchar_t)w; J.pass[J.passLen] = 0; }
        }
        return 0;
    case WM_NEEDPASS:
        ShowWindow(h, SW_SHOW); SetForegroundWindow(h); SetFocus(h); plat_beep(3); return 0;
    case WM_JOBDONE: {
        int r = (int)w;
        J.tEnd = now_s();
        if (!r) {
            J.state = PS_DONE; J.frac = 1;
            plat_beep(1);
            J.closeLen = 1.6; J.closeAt = J.tEnd + J.closeLen;
        } else if (r == S_ERR_CANCEL) {
            DestroyWindow(h);
        } else {
            J.state = PS_ERR; jobErr = r;
            swprintf(J.cur, 260, L"%ls", T(r));
            J.closeLen = 8; J.closeAt = J.tEnd + J.closeLen;
            ShowWindow(h, SW_SHOWNOACTIVATE);
            plat_beep(2);
        }
        return 0;
    }
    case WM_TIMER:
        if (w != TIMER_FRAME) return 0;
        {
            double t = now_s(), dt = t - lastT; lastT = t;
            if (!IsWindowVisible(h) && t - J.t0 > 0.12 && J.closeAt == 0) ShowWindow(h, SW_SHOWNOACTIVATE);
            POINT cp = {-100000, -100000}; RECT wr;
            J.hover = GetCursorPos(&cp) && GetWindowRect(h, &wr) && PtInRect(&wr, cp);
            if (J.hover && J.closeAt > 0 && J.state >= PS_DONE && J.closeAt - t < 1.5) J.closeAt = t + 1.5;
            double fin = (t - J.t0 - 0.12) / 0.18, fout = J.closeAt > 0 ? (J.closeAt + 0.35 - t) / 0.35 : 1;
            if (fin > 1) fin = 1;
            if (fin < 0) fin = 0;
            if (fout > 1) fout = 1;
            if (J.closeAt > 0 && fout <= 0) { DestroyWindow(h); return 0; }
            if (!IsWindowVisible(h)) return 0;
            SetLayeredWindowAttributes(h, 0, (BYTE)(255 * fin * fout), LWA_ALPHA);
            g_init(fbJob.px, PW_W, PW_H);
            pw_frame(t, dt);
            fb_blit(h, &fbJob);
        }
        return 0;
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE: plat_job_close(); return 0;
    case WM_DESTROY: jobWnd = NULL; PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void frame_main(void) {
    double t = now_s(), dt = t - lastT;
    if (dt > 0.1) dt = 0.1;
    if (dt <= 0) dt = 1.0 / 60;
    lastT = t;
    g_init(fbMain.px, WIN_W, WIN_H);
    ui_frame(t, dt);
    fb_blit(mainWnd, &fbMain);
}

static void main_extract(const wchar_t *p) {
    wchar_t cmd[1200]; swprintf(cmd, 1200, L"\"%ls\"", p);
    ShellExecuteW(NULL, L"open", exePath, cmd, NULL, SW_SHOWNORMAL);
}

static LRESULT CALLBACK main_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_NCHITTEST: {
        POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(h, &p);
        return ui_hit(p.x / scale, p.y / scale) ? HTCLIENT : HTCAPTION;
    }
    case WM_NCMOUSEMOVE: ui_mouse_move(-100, -100); return DefWindowProcW(h, m, w, l);
    case WM_SETCURSOR:
        SetCursor(LoadCursor(NULL, LOWORD(l) == HTCLIENT ? IDC_HAND : IDC_ARROW)); return TRUE;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT te = {sizeof te, TME_LEAVE, h, 0}; TrackMouseEvent(&te);
        ui_mouse_move(GET_X_LPARAM(l) / scale, GET_Y_LPARAM(l) / scale); return 0;
    }
    case WM_MOUSELEAVE: ui_mouse_move(-100, -100); return 0;
    case WM_LBUTTONDOWN: SetCapture(h); ui_mouse_down(GET_X_LPARAM(l) / scale, GET_Y_LPARAM(l) / scale); return 0;
    case WM_LBUTTONUP: ReleaseCapture(); ui_mouse_up(GET_X_LPARAM(l) / scale, GET_Y_LPARAM(l) / scale); return 0;
    case WM_KEYDOWN: ui_key((int)w); return 0;
    case WM_CHAR: ui_char((int)w); return 0;
    case WM_POLDONE: {
        int r = (int)(INT_PTR)w;
        A.polBusy = 0;
        plat_refresh_assoc();
        if (l) return 0;
        if (!r) { ui_set_status(ST_OK, L"%ls", A.nOk == A.nOn ? T(S_ST_READY) : T(S_ST_POL_OK)); plat_beep(1); }
        else if (r == 3) ui_set_status(ST_ERR, L"%ls", T(S_ST_POL_FOREIGN));
        else { ui_set_status(ST_ERR, L"%ls", T(S_ST_POL_FAIL)); plat_beep(2); }
        return 0;
    }
    case WM_DROPFILES: {
        HDROP d = (HDROP)w; UINT n = DragQueryFileW(d, 0xFFFFFFFF, NULL, 0);
        int added = 0, full = 0, ext = 0;
        for (UINT i = 0; i < n; i++) {
            wchar_t p[1040]; DragQueryFileW(d, i, p, 1040);
            if (!A.packOpen && ex_is_archive(p) && ext < 16) { main_extract(p); ext++; continue; }
            if (A.packBusy) continue;
            int r = pack_add(p); added += r > 0; full |= r < 0;
        }
        DragFinish(d);
        if (added && !A.packOpen) A.packOpen = 1;
        pack_added(added, full);
        SetForegroundWindow(h);
        return 0;
    }
    case WM_MOUSEWHEEL: ui_wheel(GET_WHEEL_DELTA_WPARAM(w)); return 0;
    case WM_PACKDONE: {
        int r = (int)w;
        A.packBusy = 0;
        if (!r) {
            const wchar_t *b = wcsrchr(packOut, L'\\');
            ui_set_status(ST_OK, L"%ls: %ls", T(S_ST_PACKED), b ? b + 1 : packOut);
            plat_beep(1);
            EnterCriticalSection(&packCs); NPK = 0; LeaveCriticalSection(&packCs);
            A.packName[0] = 0; A.packDirCustom = 0;
            plat_pack_refresh();
        } else if (r == S_ERR_CANCEL) ui_set_status(ST_INFO, L"%ls", T(S_ERR_CANCEL));
        else { ui_set_status(ST_ERR, L"%ls", T(r)); plat_beep(2); }
        return 0;
    }
    case WM_SHOWME:
        if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
        ShowWindow(h, SW_SHOW); SetForegroundWindow(h); return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) != WA_INACTIVE) plat_refresh_assoc();
        return 0;
    case WM_SETTINGCHANGE: plat_refresh_assoc(); return 0;
    case WM_TIMER:
        if (IsWindowVisible(h) && !IsIconic(h)) frame_main();
        return 0;
    case WM_DPICHANGED: {
        int dpi = HIWORD(w); scale = dpi / 96 < 1 ? 1 : dpi / 96;
        RECT *r = (RECT *)l;
        SetWindowPos(h, NULL, r->left, r->top, WIN_W * scale, WIN_H * scale, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); frame_main(); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void zip_push(const wchar_t *p) {
    for (int i = 0; i < nzip; i++) if (!_wcsicmp(zipPaths[i], p)) return;
    if (nzip == capzip) { capzip = capzip ? capzip * 2 : 32; zipPaths = realloc(zipPaths, sizeof(wchar_t *) * capzip); }
    zipPaths[nzip++] = _wcsdup(p);
}

static LRESULT CALLBACK coll_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COPYDATA) {
        COPYDATASTRUCT *cd = (COPYDATASTRUCT *)l;
        if (cd->dwData == COPY_ZIP && cd->cbData >= 2 && cd->cbData < 4096) {
            wchar_t p[2050]; memcpy(p, cd->lpData, cd->cbData); p[cd->cbData / 2] = 0; p[2049] = 0;
            zip_push(p);
            SetTimer(h, TIMER_COLLECT, 450, NULL);
        }
        return TRUE;
    }
    if (m == WM_TIMER) { KillTimer(h, TIMER_COLLECT); DestroyWindow(h); return 0; }
    if (m == WM_DESTROY) { collWnd = NULL; PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, m, w, l);
}

static ATOM reg(const wchar_t *name, WNDPROC proc, UINT style) {
    WNDCLASSEXW wc = {sizeof wc};
    wc.style = style; wc.lpfnWndProc = proc; wc.hInstance = hinst;
    wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(1)); wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.lpszClassName = name;
    return RegisterClassExW(&wc);
}

static void start_job_window(int kind) {
    memset((void *)&J, 0, sizeof J);
    J.t0 = now_s(); J.state = PS_RUN; J.kind = kind;
    ex_pass_cb = ask_pass;
    passEv = CreateEventW(NULL, FALSE, FALSE, NULL);
    fb_make(&fbJob, PW_W, PW_H);
    reg(L"PixPackJob", job_proc, CS_DROPSHADOW);
    int x, y; place_job_window(&x, &y);
    jobWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, L"PixPackJob", L"PixPack", WS_POPUP,
                             x, y, PW_W * scale, PW_H * scale, NULL, NULL, hinst, NULL);
    SetLayeredWindowAttributes(jobWnd, 0, 0, LWA_ALPHA);
    timeBeginPeriod(1);
    SetTimer(jobWnd, TIMER_FRAME, 15, NULL);
    CloseHandle(CreateThread(NULL, 0, job_thread, NULL, 0, NULL));
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    timeEndPeriod(1);
}

static void first_run(void) {
    if (A.firstDone) return;
    assoc_register(exePath);
    if (A.zipMenu) assoc_zipmenu(exePath, 1);
    A.firstDone = 1; plat_save_settings();
}

static int run_zip(int argc, wchar_t **argv, int from) {
    for (int i = from; i < argc; i++) zip_push(argv[i]);
    HANDLE mx = CreateMutexW(NULL, TRUE, L"Local\\PixPack.ZipCollect");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        for (int t = 0; t < 60; t++) {
            HWND c = FindWindowW(L"PixPackCollect", NULL);
            if (c) {
                int ok = 1;
                for (int i = 0; i < nzip; i++) {
                    COPYDATASTRUCT cd = {COPY_ZIP, (DWORD)((wcslen(zipPaths[i]) + 1) * sizeof(wchar_t)), zipPaths[i]};
                    DWORD_PTR res = 0;
                    if (!SendMessageTimeoutW(c, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 2000, &res) || !res) ok = 0;
                }
                if (ok) return 0;
                break;
            }
            Sleep(50);
        }
    } else {
        reg(L"PixPackCollect", coll_proc, 0);
        collWnd = CreateWindowExW(0, L"PixPackCollect", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, hinst, NULL);
        SetTimer(collWnd, TIMER_COLLECT, 600, NULL);
        MSG msg;
        while (GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        ReleaseMutex(mx); CloseHandle(mx);
    }
    if (!nzip) return 1;
    start_job_window(JOB_ZIP);
    return jobErr;
}


static void save_bmp(const wchar_t *dir, const wchar_t *name, uint32_t *px, int w, int h) {
    wchar_t p[1100]; swprintf(p, 1100, L"%ls\\%ls.bmp", dir, name);
    BITMAPFILEHEADER fh = {0x4D42, (DWORD)(54 + w * h * 4), 0, 0, 54};
    BITMAPINFOHEADER bh = {sizeof bh, w, -h, 1, 32, BI_RGB};
    HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD wr; WriteFile(f, &fh, 14, &wr, NULL); WriteFile(f, &bh, 40, &wr, NULL); WriteFile(f, px, w * h * 4, &wr, NULL);
    CloseHandle(f);
}
static int cli_shots(const wchar_t *dir) {
    fb_make(&fbMain, WIN_W, WIN_H); fb_make(&fbJob, PW_W, PW_H);
    for (int l = 0; l < 3; l++) {
        A.lang = l; A.firstDone = 1;
        for (int k = 0; k < 2; k++) {
            ui_init();
            ext_load(L".lzh;.lha;.taz", k ? L".iso;.jar" : L"");
            for (int i = 0; i < NX; i++) X[i].ok = X[i].on && (k || i % 3 == 0);
            A.nOn = 0; A.nOk = 0; for (int i = 0; i < NX; i++) { A.nOn += X[i].on; A.nOk += X[i].on && X[i].ok; }
            A.pol = k ? POL_OURS : POL_NONE;
            if (!k) ui_set_status(ST_WARN, L"%ls", T(S_ST_SETTINGS));
            for (int f = 0; f < 3; f++) { g_init(fbMain.px, WIN_W, WIN_H); ui_frame(10.0 + f, 0.016); }
            wchar_t n[32]; swprintf(n, 32, L"main_%d_%d", l, k); save_bmp(dir, n, fbMain.px, WIN_W, WIN_H);
        }
        static const int st[5] = {PS_RUN, PS_PASS, PS_DONE, PS_ERR, PS_RUN};
        for (int k = 0; k < 5; k++) {
            memset((void *)&J, 0, sizeof J);
            J.kind = k == 4 ? JOB_ZIP : JOB_EXTRACT; J.state = st[k]; J.t0 = 0; J.tEnd = 2;
            wcscpy(J.title, k == 4 ? L"Мои документы.zip" : L"Фотографии отпуска 2026 - финальная версия.7z");
            wcscpy(J.cur, L"Фотографии/Море/IMG_20260714_183012.jpg");
            wcscpy(J.result, L"E:\\Downloads\\Фотографии отпуска 2026");
            J.frac = 0.43; J.files = 128; J.bytes = 734003200ull;
            if (k >= 2 && k != 4) { J.closeLen = k == 3 ? 8 : 1.6; J.closeAt = 3.2 + J.closeLen * 0.6; }
            if (k == 1) { wcscpy(J.pass, L"secret"); J.passLen = 6; }
            if (k == 3) { wcscpy(J.cur, T(S_ERR_ENC)); wcscpy(J.msg, L"The file content is encrypted, but currently not supported"); }
            for (int f = 0; f < 3; f++) { g_init(fbJob.px, PW_W, PW_H); pw_frame(3.0 + f * 0.1, 0.016); }
            wchar_t n[32]; swprintf(n, 32, L"job_%d_%d", l, k); save_bmp(dir, n, fbJob.px, PW_W, PW_H);
        }
    }
    A.lang = 0; A.packOpen = 1;
    static const wchar_t *fake[] = {L"E:\\Фото\\Отпуск 2026", L"E:\\Фото\\IMG_20260714_183012.jpg", L"E:\\Фото\\IMG_20260714_183544.jpg", L"E:\\Фото\\видео с моря очень длинное название файла.mp4", L"E:\\Фото\\notes.txt"};
    for (int k = 0; k < 3; k++) {
        NPK = 0;
        if (k) for (int i = 0; i < 5; i++) { wcscpy(PK[i].path, fake[i]); PK[i].dir = i == 0; PK[i].size = i == 4 ? -1 : (int64_t)(i + 1) * 3456789; PK[i].id = i; NPK++; }
        A.packTotal = 51851835; A.packPending = 1; wcscpy(A.packDir, L"E:\\Фото"); wcscpy(A.packAuto, L"Фото");
        A.packName[0] = 0; A.packBusy = k == 2; A.packFmt = k == 2;
        A.packLevel = k == 0 ? 0 : k == 1 ? 6 : 9;
        if (k == 2) { wcscpy(A.packName, L"Отпуск-2026"); J.frac = 0.37; }
        ui_init();
        for (int f = 0; f < 3; f++) { g_init(fbMain.px, WIN_W, WIN_H); ui_frame(10.0 + f, 0.016); }
        wchar_t nm[32]; swprintf(nm, 32, L"pack_%d", k); save_bmp(dir, nm, fbMain.px, WIN_W, WIN_H);
    }
    A.packOpen = 0; A.packBusy = 0; NPK = 0;
    cprint(L"shots ok\r\n");
    return 0;
}

static uint32_t *demoCv;
static int demoN;
static void demo_blit(const uint32_t *src, int w, int h, int x, int y) {
    for (int r = 0; r < h; r++) {
        int yy = y + r; if (yy < 0 || yy >= 540) continue;
        for (int c = 0; c < w; c++) { int xx = x + c; if (xx >= 0 && xx < 860) demoCv[yy * 860 + xx] = src[r * w + c]; }
    }
}
static void demo_desk(int tileHot) {
    g_init(demoCv, 860, 540);
    g_fill(0, 0, 860, 540, 0x07090E);
    for (int y = 0; y < 540; y += 22) g_fill(0, y, 860, 1, 0x10141C);
    for (int x = 0; x < 860; x += 22) g_fill(x, 0, 1, 540, 0x10141C);
    static const wchar_t *nm[3] = {L"Vacation 2026.7z", L"Project files.zip", L"Music.rar"};
    for (int i = 0; i < 3; i++) {
        int x = 36, y = 40 + i * 96;
        if (i == 0 && tileHot) { g_fill(x - 8, y - 6, 112, 84, 0x1E2A44); g_rect(x - 8, y - 6, 112, 84, 1, 0x4A6AA8); }
        g_icon(x + 30, y + 4, &IC_ZIP, 4, 0xC8B48A);
        g_textc(x + 48, y + 58, nm[i], 1, 0xE0E0E0);
        (void)0;
    }
    g_fill(0, 516, 860, 24, 0x0F121A);
}
static void demo_frame(const wchar_t *dir) {
    wchar_t n[32]; swprintf(n, 32, L"f_%04d", demoN++);
    save_bmp(dir, n, demoCv, 860, 540);
}
static int cli_demo(const wchar_t *dir) {
    fb_make(&fbMain, WIN_W, WIN_H); fb_make(&fbJob, PW_W, PW_H);
    demoCv = malloc(860 * 540 * 4); demoMode = 1;
    A.lang = 1; A.firstDone = 1; A.sound = 0;
    ext_load(L".lzh;.lha;.taz", L".iso;.jar");
    for (int i = 0; i < NX; i++) X[i].ok = X[i].on;
    A.nOn = 0; A.nOk = 0; for (int i = 0; i < NX; i++) { A.nOn += X[i].on; A.nOk += X[i].on && X[i].ok; }
    A.pol = POL_OURS;
    ui_init();
    double t = 10, dt = 1.0 / 15;
    for (int f = 0; f < 36; f++, t += dt) {
        g_init(fbMain.px, WIN_W, WIN_H); ui_frame(t, dt);
        demo_desk(0); demo_blit(fbMain.px, WIN_W, WIN_H, 210, 10); demo_frame(dir);
    }
    for (int f = 0; f < 12; f++) { demo_desk(f >= 4); demo_frame(dir); }
    memset((void *)&J, 0, sizeof J);
    J.kind = JOB_EXTRACT; J.state = PS_RUN; J.t0 = t; J.tEnd = 0;
    wcscpy(J.title, L"Vacation 2026.7z");
    static const wchar_t *files[] = {L"Vacation 2026/Beach/IMG_20260714_183012.jpg", L"Vacation 2026/Beach/IMG_20260714_183544.jpg", L"Vacation 2026/Video/sunset.mp4", L"Vacation 2026/Hotel/IMG_20260716_090210.jpg"};
    for (int f = 0; f < 45; f++, t += dt) {
        J.frac = f / 44.0; J.files = f * 3; J.bytes = (uint64_t)(J.frac * 734003200.0);
        wcscpy(J.cur, files[(f / 12) % 4]);
        g_init(fbJob.px, PW_W, PW_H); pw_frame(t, dt);
        demo_desk(1); demo_blit(fbJob.px, PW_W, PW_H, 860 - PW_W - 16, 516 - PW_H - 12); demo_frame(dir);
    }
    J.state = PS_DONE; J.frac = 1; J.files = 132; J.bytes = 734003200ull; J.tEnd = t;
    wcscpy(J.result, L"D:\\Downloads\\Vacation 2026");
    for (int f = 0; f < 30; f++, t += dt) {
        g_init(fbJob.px, PW_W, PW_H); pw_frame(t, dt);
        demo_desk(1); demo_blit(fbJob.px, PW_W, PW_H, 860 - PW_W - 16, 516 - PW_H - 12); demo_frame(dir);
    }
    static const wchar_t *fake[] = {L"D:\\Photos\\Vacation 2026", L"D:\\Photos\\IMG_20260714_183012.jpg", L"D:\\Photos\\IMG_20260714_183544.jpg", L"D:\\Photos\\sunset over the sea.mp4", L"D:\\Photos\\notes.txt"};
    A.packOpen = 1; NPK = 0;
    A.packTotal = 51851835; A.packPending = 0; wcscpy(A.packDir, L"D:\\Photos"); wcscpy(A.packAuto, L"Photos 14-16.07.2026");
    A.packName[0] = 0; A.packBusy = 0; A.packFmt = 0; A.packLevel = 0;
    memset((void *)&J, 0, sizeof J);
    ui_init();
    for (int f = 0; f < 60; f++, t += dt) {
        if (f == 10 || f == 14 || f == 18 || f == 22 || f == 26) { int i = (f - 10) / 4; wcscpy(PK[i].path, fake[i]); PK[i].dir = i == 0; PK[i].size = i == 4 ? -1 : (int64_t)(i + 1) * 3456789; PK[i].id = i; NPK++; }
        A.packLevel = f < 34 ? 0 : f < 46 ? 6 : 9;
        g_init(fbMain.px, WIN_W, WIN_H); ui_frame(t, dt);
        demo_desk(0); demo_blit(fbMain.px, WIN_W, WIN_H, 210, 10); demo_frame(dir);
    }
    A.packBusy = 1; J.kind = JOB_ZIP; J.state = PS_RUN; J.t0 = t;
    for (int f = 0; f < 30; f++, t += dt) {
        J.frac = f / 29.0;
        g_init(fbMain.px, WIN_W, WIN_H); ui_frame(t, dt);
        demo_desk(0); demo_blit(fbMain.px, WIN_W, WIN_H, 210, 10); demo_frame(dir);
    }
    A.packBusy = 0; NPK = 0; A.packOpen = 0;
    J.state = PS_DONE; J.frac = 1; J.files = 5; J.bytes = 51851835; J.tEnd = t;
    wcscpy(J.title, L"Photos 14-16.07.2026.zip"); wcscpy(J.result, L"D:\\Photos\\Photos 14-16.07.2026.zip");
    for (int f = 0; f < 36; f++, t += dt) {
        g_init(fbJob.px, PW_W, PW_H); pw_frame(t, dt);
        g_init(fbMain.px, WIN_W, WIN_H); ui_frame(t, dt);
        demo_desk(0); demo_blit(fbMain.px, WIN_W, WIN_H, 210, 10); demo_blit(fbJob.px, PW_W, PW_H, 860 - PW_W - 16, 516 - PW_H - 12); demo_frame(dir);
    }
    cprint(L"demo %d frames\r\n", demoN);
    return 0;
}

static int cli(int argc, wchar_t **argv) {
    cli_attach();
    const wchar_t *c = argv[1];
    if (!wcscmp(c, L"--register")) { int ok = assoc_register(exePath); assoc_zipmenu(exePath, 1); A.firstDone = 1; plat_save_settings(); cprint(L"register %ls\r\n", ok ? L"ok" : L"partial"); return !ok; }
    if (!wcscmp(c, L"--unregister")) { assoc_unregister(); assoc_zipmenu(exePath, 0); A.firstDone = 0; plat_save_settings(); cprint(L"unregister ok\r\n"); return 0; }
    if (!wcscmp(c, L"--shots") && argc > 2) return cli_shots(argv[2]);
    if (!wcscmp(c, L"--demo") && argc > 2) return cli_demo(argv[2]);
    if (!wcscmp(c, L"--check")) {
        int n = assoc_check(exePath), on = 0;
        for (int i = 0; i < NX; i++) { on += X[i].on; cprint(L"%ls %ls%ls\r\n", X[i].e, X[i].on ? L"" : L"off ", X[i].ok ? L"pixpack" : L"other"); }
        cprint(L"total %d/%d policy %d\r\n", n, on, assoc_policy_state(exePath)); return 0;
    }
    if (!wcscmp(c, L"--x") && argc > 2) {
        int mode = argc > 3 ? _wtoi(argv[3]) : A.mode;
        ex_pass_cb = ask_pass;
        A.recycle = 0;
        double t0 = now_s();
        int r = ex_extract(argv[2], mode, selList, 64, &nSel);
        if (r) { cprint(L"error %d %ls | %ls\r\n", r, T(r), J.msg); return 10 + r; }
        cprint(L"ok files %llu bytes %llu %.0f ms\r\n", (unsigned long long)J.files, (unsigned long long)J.bytes, (now_s() - t0) * 1000);
        for (int i = 0; i < nSel; i++) cprint(L"out %ls\r\n", selList + (size_t)i * 1040);
        return 0;
    }
    if (!wcscmp(c, L"--autoname") && argc > 2) {
        wchar_t nm[96];
        if (argc > 4 && !wcscmp(argv[2], L"--lang")) { A.lang = _wtoi(argv[3]); argv += 2; argc -= 2; }
        ex_auto_name(argv + 2, argc - 2, nm, 96);
        cprint(L"name %ls\r\n", nm); return 0;
    }
    if (!wcscmp(c, L"--estimate") && argc > 4) {
        A.packFmt = _wtoi(argv[2]); A.packLevel = _wtoi(argv[3]);
        estEv = CreateEventW(NULL, FALSE, FALSE, NULL);
        CloseHandle(CreateThread(NULL, 0, est_thread, NULL, 0, NULL));
        for (int i = 4; i < argc; i++) pack_add(argv[i]);
        EnterCriticalSection(&packCs);
        for (int i = 0; i < NPK; i++) PK[i].size = tree_size(PK[i].path, 0);
        LeaveCriticalSection(&packCs);
        plat_pack_refresh();
        int64_t e = 0;
        for (int k = 0; k < 600 && !plat_pack_estimate(&e); k++) Sleep(20);
        cprint(L"estimate %lld total %lld\r\n", (long long)e, (long long)A.packTotal);
        return 0;
    }
    if (!wcscmp(c, L"--pack") && argc > 5) {
        wchar_t out[1040];
        const wchar_t *lv = wcschr(argv[4], L':');
        int r = ex_pack(argv + 5, argc - 5, argv[2], argv[3][0] ? argv[3] : L"archive", _wtoi(argv[4]), lv ? _wtoi(lv + 1) : 6, out, 1040);
        if (r) { cprint(L"error %d %ls | %ls\r\n", r, T(r), J.msg); return 10 + r; }
        cprint(L"ok files %llu out %ls\r\n", (unsigned long long)J.files, out);
        return 0;
    }
    if (!wcscmp(c, L"--z") && argc > 2) {
        for (int i = 2; i < argc; i++) zip_push(argv[i]);
        int r = ex_zip(zipPaths, nzip, selList, 1040);
        if (r) { cprint(L"error %d %ls | %ls\r\n", r, T(r), J.msg); return 10 + r; }
        cprint(L"ok files %llu out %ls\r\n", (unsigned long long)J.files, selList);
        return 0;
    }
    cprint(L"usage: PixPack [ARCHIVE] | --zip PATH... | --register | --unregister | --check | --x ARCHIVE [MODE] | --z PATH...\r\n");
    return 1;
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE hp, PWSTR cmdl, int show) {
    (void)hp; (void)cmdl;
    hinst = hi;
    setlocale(LC_ALL, "");
    InitializeCriticalSection(&packCs);
    PK = calloc(MAXPK, sizeof(PItem));
    selList = calloc(64 * 1040, sizeof(wchar_t));
    InitializeCriticalSection(&logCs);
    QueryPerformanceFrequency(&qpf); QueryPerformanceCounter(&qp0);
    font_init();
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    typedef BOOL (WINAPI *SDAC)(HANDLE); SDAC sdac = (SDAC)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
    if (!sdac || !sdac((HANDLE)-4)) SetProcessDPIAware();
    typedef UINT (WINAPI *GDFS)(void); GDFS gdfs = (GDFS)GetProcAddress(u32, "GetDpiForSystem");
    UINT dpi = gdfs ? gdfs() : 96;
    scale = dpi / 96 < 1 ? 1 : (int)(dpi / 96);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    load_settings();
    { static const float ok[] = {783.99f, 1174.66f}, er[] = {311.13f, 207.65f}, tk[] = {1318.5f};
      synth(wavOk, 22050, ok, 2, 0.07f); synth(wavErr, 22050, er, 2, 0.18f); synth(wavTick, 4000, tk, 1, 0.05f); }
    int argc; wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc > 1 && !wcscmp(argv[1], L"--zip")) { first_run(); return run_zip(argc, argv, 2); }
    if (argc > 1 && !wcsncmp(argv[1], L"--admin-", 8)) return assoc_admin(argc, argv, exePath);
    if (argc > 1 && argv[1][0] == L'-' && argv[1][1] == L'-') return cli(argc, argv);
    if (argc > 1) {
        first_run();
        GetFullPathNameW(argv[1], 1040, jobPath, NULL);
        start_job_window(JOB_EXTRACT);
        return jobErr;
    }

    HANDLE mx = CreateMutexW(NULL, TRUE, L"Local\\PixPack.Main");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND o = FindWindowW(L"PixPackWnd", NULL);
        if (o) { AllowSetForegroundWindow(ASFW_ANY); PostMessageW(o, WM_SHOWME, 0, 0); }
        return 0;
    }
    (void)mx;
    int wasFirst = !A.firstDone;
    first_run();
    plat_refresh_assoc();
    ui_init();
    int autoDefault = wasFirst && A.nOk < A.nOn && A.pol == POL_NONE;
    if (wasFirst && !autoDefault) ui_set_status(ST_OK, L"%ls. %ls", T(S_ST_FIRST), T(S_ST_READY));
    log_add(L"APP", L"%ls %ls started", APP_NAME, APP_VERSION);
    sizeEv = CreateEventW(NULL, FALSE, FALSE, NULL);
    estEv = CreateEventW(NULL, FALSE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, est_thread, NULL, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, size_thread, NULL, 0, NULL));
    A.packFmt = geti(L"packfmt", 0) ? FMT_7Z : FMT_ZIP;
    plat_pack_refresh();
    fb_make(&fbMain, WIN_W, WIN_H);
    reg(L"PixPackWnd", main_proc, CS_DROPSHADOW);
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int W = WIN_W * scale, Hh = WIN_H * scale;
    mainWnd = CreateWindowExW(WS_EX_APPWINDOW | WS_EX_ACCEPTFILES, L"PixPackWnd", L"PixPack", WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU,
                              wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - Hh) / 2, W, Hh, NULL, NULL, hi, NULL);
    typedef BOOL (WINAPI *CWMFE)(HWND, UINT, DWORD, void *);
    CWMFE cw = (CWMFE)GetProcAddress(u32, "ChangeWindowMessageFilterEx");
    if (cw) { cw(mainWnd, WM_DROPFILES, 1, NULL); cw(mainWnd, WM_COPYDATA, 1, NULL); cw(mainWnd, 0x0049, 1, NULL); cw(mainWnd, WM_SHOWME, 1, NULL); }
    timeBeginPeriod(1);
    SetTimer(mainWnd, TIMER_FRAME, 15, NULL);
    ShowWindow(mainWnd, show);
    if (autoDefault) plat_make_default();
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    timeEndPeriod(1);
    return 0;
}
