#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <errno.h>
#include <wctype.h>
#include <archive.h>
#include <archive_entry.h>
#include "app.h"

const char *(*ex_pass_cb)(void);

const wchar_t *EXTS[NEXT] = {
    L".zip", L".7z", L".rar", L".tar", L".gz", L".tgz", L".bz2", L".tbz2", L".tbz", L".xz", L".txz",
    L".zst", L".tzst", L".lzma", L".tlz", L".cab", L".lzh", L".lha", L".cpio", L".z", L".taz", L".001"
};

#define MAXVOL 256

static int ends_with(const wchar_t *s, const wchar_t *suf) {
    size_t a = wcslen(s), b = wcslen(suf);
    return a >= b && !_wcsicmp(s + a - b, suf);
}

int ex_is_archive(const wchar_t *path) {
    const wchar_t *b = wcsrchr(path, L'\\'); b = b ? b + 1 : path;
    for (int i = 0; i < NEXT; i++) if (ends_with(b, EXTS[i])) return 1;
    for (int i = 0; i < NX; i++) if (X[i].on && ends_with(b, X[i].e)) return 1;
    const wchar_t *d = wcsrchr(b, L'.');
    if (d && (d[1] == L'r' || d[1] == L'R') && iswdigit(d[2]) && iswdigit(d[3]) && !d[4]) return 1;
    return 0;
}

static int file_exists(const wchar_t *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

static uint64_t file_size(const wchar_t *p) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) return 0;
    return ((uint64_t)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
}

static int volumes(const wchar_t *path, wchar_t vols[][1040], int max) {
    wchar_t dir[1040], name[520];
    wcscpy(dir, path);
    wchar_t *sl = wcsrchr(dir, L'\\');
    if (sl) { wcscpy(name, sl + 1); sl[1] = 0; } else { wcscpy(name, dir); dir[0] = 0; }
    size_t n = wcslen(name);
    wchar_t *pp = NULL;
    for (wchar_t *q = name; *q; q++) if (!_wcsnicmp(q, L".part", 5)) pp = q;
    if (pp && ends_with(name, L".rar")) {
        wchar_t *dg = pp + 5; int w = 0; while (iswdigit(dg[w])) w++;
        if (w > 0 && !_wcsicmp(dg + w, L".rar")) {
            int k = 0;
            for (int i = 1; k < max; i++) {
                wchar_t f[1040]; swprintf(f, 1040, L"%ls%.*ls%0*d.rar", dir, (int)(dg - name), name, w, i);
                if (!file_exists(f)) break;
                wcscpy(vols[k++], f);
            }
            if (k) return k;
        }
    }
    if (n > 4 && name[n - 4] == L'.' && iswdigit(name[n - 3]) && iswdigit(name[n - 2]) && iswdigit(name[n - 1])) {
        int k = 0;
        for (int i = 1; k < max; i++) {
            wchar_t f[1040]; swprintf(f, 1040, L"%ls%.*ls.%03d", dir, (int)(n - 4), name, i);
            if (!file_exists(f)) break;
            wcscpy(vols[k++], f);
        }
        if (k) return k;
    }
    if (ends_with(name, L".rar")) {
        int k = 0; wcscpy(vols[k++], path);
        for (int i = 0; k < max && i < 100; i++) {
            wchar_t f[1040]; swprintf(f, 1040, L"%ls%.*lsr%02d", dir, (int)(n - 3), name, i);
            if (!file_exists(f)) break;
            wcscpy(vols[k++], f);
        }
        return k;
    }
    wcscpy(vols[0], path);
    return 1;
}

static void base_name(const wchar_t *path, wchar_t *out, int raw) {
    const wchar_t *b = wcsrchr(path, L'\\'); b = b ? b + 1 : path;
    wcscpy(out, b);
    static const wchar_t *strip[] = {L".001", L".zip", L".7z", L".rar", L".gz", L".bz2", L".xz", L".zst", L".lzma", L".z", L".tgz", L".tbz2", L".tbz", L".txz", L".tzst", L".tlz", L".taz", L".tar", L".cab", L".lzh", L".lha", L".cpio"};
    for (int pass = 0; pass < 3; pass++) {
        int did = 0;
        size_t n = wcslen(out);
        if (pass == 0 && n > 4 && out[n - 4] == L'.' && iswdigit(out[n - 3]) && iswdigit(out[n - 2]) && iswdigit(out[n - 1])) { out[n - 4] = 0; did = 1; }
        wchar_t *pp = NULL;
        for (wchar_t *q = out; *q; q++) if (!_wcsnicmp(q, L".part", 5)) pp = q;
        if (pp && ends_with(out, L".rar")) { wchar_t *dg = pp + 5; while (iswdigit(*dg)) dg++; if (!_wcsicmp(dg, L".rar")) { *pp = 0; did = 1; } }
        for (int i = 0; i < (int)(sizeof strip / sizeof *strip) && !did; i++)
            if (ends_with(out, strip[i]) && wcslen(out) > wcslen(strip[i])) { out[wcslen(out) - wcslen(strip[i])] = 0; did = 1; if (raw) return; }
        if (!did) break;
    }
    if (!out[0]) wcscpy(out, L"archive");
}

static int reserved(const wchar_t *c) {
    static const wchar_t *R[] = {L"CON", L"PRN", L"AUX", L"NUL", L"CONIN$", L"CONOUT$"};
    wchar_t s[16]; int k = 0;
    while (c[k] && c[k] != L'.' && k < 15) { s[k] = towupper(c[k]); k++; }
    s[k] = 0;
    if (c[k] && c[k] != L'.') return 0;
    for (int i = 0; i < 6; i++) if (!wcscmp(s, R[i])) return 1;
    if (k == 4 && (!wcsncmp(s, L"COM", 3) || !wcsncmp(s, L"LPT", 3)) && s[3] >= L'0' && s[3] <= L'9') return 1;
    return 0;
}

static int clean_path(const wchar_t *in, wchar_t *out, int max) {
    int k = 0; out[0] = 0;
    const wchar_t *p = in;
    while (*p) {
        while (*p == L'/' || *p == L'\\') p++;
        if (!*p) break;
        const wchar_t *e = p; while (*e && *e != L'/' && *e != L'\\') e++;
        int len = (int)(e - p);
        if ((len == 1 && p[0] == L'.') || (len == 2 && p[0] == L'.' && p[1] == L'.')) { p = e; continue; }
        wchar_t comp[300]; int c = 0;
        for (int i = 0; i < len && c < 255; i++) {
            wchar_t ch = p[i];
            if (ch < 32 || wcschr(L"<>:\"|?*", ch)) ch = L'_';
            comp[c++] = ch;
        }
        while (c > 0 && (comp[c - 1] == L'.' || comp[c - 1] == L' ')) c--;
        comp[c] = 0;
        if (!c) wcscpy(comp, L"_"), c = 1;
        if (reserved(comp)) { memmove(comp + 1, comp, (c + 1) * sizeof(wchar_t)); comp[0] = L'_'; c++; }
        if (k + c + 2 >= max) return 0;
        if (k) out[k++] = L'\\';
        wmemcpy(out + k, comp, c); k += c; out[k] = 0;
        p = e;
    }
    return k > 0;
}

static void unique(const wchar_t *dir, const wchar_t *name, int isDir, wchar_t *out) {
    swprintf(out, 1040, L"%ls\\%ls", dir, name);
    if (!file_exists(out)) return;
    const wchar_t *dot = isDir ? NULL : wcsrchr(name, L'.');
    if (dot == name) dot = NULL;
    int stem = dot ? (int)(dot - name) : (int)wcslen(name);
    for (int i = 2; i < 10000; i++) {
        swprintf(out, 1040, L"%ls\\%.*ls (%d)%ls", dir, stem, name, i, dot ? dot : L"");
        if (!file_exists(out)) return;
    }
}

static void rm_tree(const wchar_t *dir) {
    wchar_t pat[1100]; swprintf(pat, 1100, L"\\\\?\\%ls\\*", dir);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            wchar_t *p = malloc(sizeof(wchar_t) * 32768);
            swprintf(p, 32768, L"%ls\\%ls", dir, fd.cFileName);
            wchar_t *lp = malloc(sizeof(wchar_t) * 32768); swprintf(lp, 32768, L"\\\\?\\%ls", p);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(lp, fd.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) rm_tree(p);
            else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryW(lp);
            else DeleteFileW(lp);
            free(p); free(lp);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    wchar_t lp[1100]; swprintf(lp, 1100, L"\\\\?\\%ls", dir);
    SetFileAttributesW(lp, FILE_ATTRIBUTE_NORMAL);
    RemoveDirectoryW(lp);
}

static int passAsked;
static const char *pass_cb(struct archive *a, void *u) {
    (void)a; (void)u;
    if (++passAsked > 6) return NULL;
    J.passWrong = passAsked > 1;
    return ex_pass_cb ? ex_pass_cb() : NULL;
}

static int classify(struct archive *a, struct archive *d) {
    const char *m = archive_error_string(a);
    int en = archive_errno(d);
    if (en == ENOSPC || (d && archive_error_string(d) && strstr(archive_error_string(d), "space"))) return S_ERR_DISK;
    if (J.cancel) return S_ERR_CANCEL;
    if (m) {
        if (strstr(m, "ncorrect passphrase") || strstr(m, "ncorrect password")) return S_ERR_PASS;
        if (strstr(m, "assphrase required")) return passAsked ? S_ERR_CANCEL : S_ERR_ENC;
        if (strstr(m, "ncrypt") || strstr(m, "nsupported encryption")) return S_ERR_ENC;
    }
    return S_ERR_CORRUPT;
}

static void detail(struct archive *a) {
    const char *m = a ? archive_error_string(a) : NULL;
    if (m) { wchar_t w[200]; MultiByteToWideChar(CP_UTF8, 0, m, -1, w, 200); w[199] = 0; swprintf(J.msg, 300, L"%ls", w); }
}

int ex_extract(const wchar_t *archive, int mode, wchar_t *selOut, int selMax, int *nSel) {
    static wchar_t (*vols)[1040];
    if (!vols) vols = calloc(MAXVOL, sizeof *vols);
    *nSel = 0; J.msg[0] = 0; passAsked = 0;
    int nv = volumes(archive, vols, MAXVOL);
    uint64_t total = 0; for (int i = 0; i < nv; i++) total += file_size(vols[i]);
    if (!total) total = 1;
    wchar_t dest[1040]; wcscpy(dest, vols[0]);
    wchar_t *sl = wcsrchr(dest, L'\\'); if (sl) *sl = 0; else wcscpy(dest, L".");
    const wchar_t *an = sl ? sl + 1 : vols[0];
    swprintf(J.title, 260, L"%ls", wcsrchr(archive, L'\\') ? wcsrchr(archive, L'\\') + 1 : archive);

    struct archive *a = archive_read_new();
    archive_read_support_format_all(a);
    archive_read_support_filter_all(a);
    archive_read_support_format_raw(a);
    archive_read_set_passphrase_callback(a, NULL, pass_cb);
    const wchar_t *vp[MAXVOL + 1]; for (int i = 0; i < nv; i++) vp[i] = vols[i]; vp[nv] = NULL;
    int r = nv > 1 ? archive_read_open_filenames_w(a, vp, 1 << 20) : archive_read_open_filename_w(a, vols[0], 1 << 20);
    if (r != ARCHIVE_OK) { detail(a); archive_read_free(a); return S_ERR_OPEN; }

    wchar_t tmp[1040];
    swprintf(tmp, 1040, L"%ls\\.pixpack-%lu-%lu", dest, GetCurrentProcessId(), GetTickCount());
    if (!CreateDirectoryW(tmp, NULL)) { archive_read_free(a); return S_ERR_WRITE; }
    SetFileAttributesW(tmp, FILE_ATTRIBUTE_HIDDEN);

    struct archive *d = archive_write_disk_new();
    archive_write_disk_set_options(d, ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_SECURE_NODOTDOT | ARCHIVE_EXTRACT_SECURE_SYMLINKS);
    int err = 0, raw = 0;
    struct archive_entry *e;
    wchar_t *full = malloc(sizeof(wchar_t) * 32768), *cl = malloc(sizeof(wchar_t) * 32768);
    while (!err) {
        r = archive_read_next_header(a, &e);
        if (r == ARCHIVE_EOF) break;
        if (r < ARCHIVE_WARN) { err = classify(a, d); detail(a); break; }
        if (J.cancel) { err = S_ERR_CANCEL; break; }
        raw = archive_format(a) == ARCHIVE_FORMAT_RAW;
        if (raw && archive_filter_count(a) < 2) { err = S_ERR_CORRUPT; break; }
        const wchar_t *pn = archive_entry_pathname_w(e);
        wchar_t rawName[520];
        if (raw) { base_name(an, rawName, 1); pn = rawName; }
        if (!pn) { const char *pm = archive_entry_pathname(e); if (!pm) continue; MultiByteToWideChar(CP_ACP, 0, pm, -1, cl, 32768); pn = cl; }
        if (archive_entry_filetype(e) == AE_IFLNK) continue;
        wchar_t *c2 = malloc(sizeof(wchar_t) * 32768);
        int ok = clean_path(pn, c2, 32000);
        if (!ok) { free(c2); continue; }
        swprintf(full, 32768, L"%ls\\%ls", tmp, c2);
        swprintf(J.cur, 260, L"%ls", c2);
        free(c2);
        archive_entry_copy_pathname_w(e, full);
        const wchar_t *hl = archive_entry_hardlink_w(e);
        if (hl) {
            wchar_t *h2 = malloc(sizeof(wchar_t) * 32768);
            if (clean_path(hl, h2, 32000)) { swprintf(cl, 32768, L"%ls\\%ls", tmp, h2); archive_entry_copy_hardlink_w(e, cl); }
            free(h2);
        }
        if (raw) archive_entry_set_perm(e, 0644);
        r = archive_write_header(d, e);
        if (r < ARCHIVE_WARN) { err = archive_errno(d) == ENOSPC ? S_ERR_DISK : S_ERR_WRITE; detail(d); break; }
        if (archive_entry_size_is_set(e) == 0 || archive_entry_size(e) > 0 || raw) {
            const void *buf; size_t sz; la_int64_t off;
            for (;;) {
                if (J.cancel) { err = S_ERR_CANCEL; break; }
                r = archive_read_data_block(a, &buf, &sz, &off);
                if (r == ARCHIVE_EOF) break;
                if (r < ARCHIVE_WARN) { err = classify(a, d); detail(a); break; }
                if (archive_write_data_block(d, buf, sz, off) < ARCHIVE_WARN) { err = archive_errno(d) == ENOSPC ? S_ERR_DISK : S_ERR_WRITE; detail(d); break; }
                J.bytes += sz;
                double f = (double)archive_filter_bytes(a, -1) / (double)total;
                J.frac = f > 0.995 ? 0.995 : f;
            }
        }
        if (!err && archive_write_finish_entry(d) < ARCHIVE_WARN) { err = archive_errno(d) == ENOSPC ? S_ERR_DISK : S_ERR_WRITE; detail(d); }
        if (!err) J.files++;
        double f = (double)archive_filter_bytes(a, -1) / (double)total;
        J.frac = f > 0.995 ? 0.995 : f;
    }
    free(full); free(cl);
    archive_write_close(d); archive_write_free(d);
    archive_read_close(a); archive_read_free(a);
    if (err) { rm_tree(tmp); return err; }

    wchar_t pat[1100]; swprintf(pat, 1100, L"%ls\\*", tmp);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    int n = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            n++;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!n) { rm_tree(tmp); return S_ERR_EMPTY; }
    wchar_t bn[520]; base_name(an, bn, 0);
    wchar_t target[1040];
    if (mode == MODE_FOLDER || (mode == MODE_SMART && n > 1)) {
        unique(dest, bn, 1, target);
        SetFileAttributesW(tmp, FILE_ATTRIBUTE_NORMAL);
        if (!MoveFileW(tmp, target)) { rm_tree(tmp); return S_ERR_WRITE; }
        if (selMax > 0) { wcscpy(selOut, target); *nSel = 1; }
    } else {
        h = FindFirstFileW(pat, &fd);
        int k = 0, bad = 0;
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
                wchar_t src[1040]; swprintf(src, 1040, L"%ls\\%ls", tmp, fd.cFileName);
                unique(dest, fd.cFileName, !!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY), target);
                if (!MoveFileW(src, target)) { bad = 1; continue; }
                if (k < selMax) { wcscpy(selOut + (size_t)k * 1040, target); k++; }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        *nSel = k;
        rm_tree(tmp);
        if (bad && !k) return S_ERR_WRITE;
    }
    swprintf(J.result, 1040, L"%ls", *nSel ? selOut : dest);
    if (A.recycle) {
        wchar_t *lst = calloc((size_t)nv * 1041 + 2, sizeof(wchar_t)); size_t o = 0;
        for (int i = 0; i < nv; i++) { wcscpy(lst + o, vols[i]); o += wcslen(vols[i]) + 1; }
        SHFILEOPSTRUCTW op = {0}; op.wFunc = FO_DELETE; op.pFrom = lst; op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
        SHFileOperationW(&op); free(lst);
    }
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, dest, NULL);
    return 0;
}

static uint64_t zipTotal;
static void walk_size(const wchar_t *p) {
    DWORD at = GetFileAttributesW(p);
    if (at == INVALID_FILE_ATTRIBUTES) return;
    if (!(at & FILE_ATTRIBUTE_DIRECTORY)) { zipTotal += file_size(p); return; }
    if (at & FILE_ATTRIBUTE_REPARSE_POINT) return;
    wchar_t pat[1100]; swprintf(pat, 1100, L"%ls\\*", p);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        wchar_t c[1100]; swprintf(c, 1100, L"%ls\\%ls", p, fd.cFileName); walk_size(c);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static int64_t ft_unix(FILETIME ft) { return (int64_t)((((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000000ULL) - 11644473600LL; }

static int zip_add(struct archive *w, const wchar_t *p, const wchar_t *rel, const wchar_t *outp, const wchar_t *partp) {
    if (J.cancel) return S_ERR_CANCEL;
    if (!_wcsicmp(p, outp) || !_wcsicmp(p, partp)) return 0;
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) return 0;
    struct archive_entry *e = archive_entry_new();
    wchar_t r2[1100]; wcscpy(r2, rel); for (wchar_t *q = r2; *q; q++) if (*q == L'\\') *q = L'/';
    archive_entry_copy_pathname_w(e, r2);
    archive_entry_set_mtime(e, ft_unix(fa.ftLastWriteTime), 0);
    int dir = !!(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    int rc = 0;
    if (dir) {
        archive_entry_set_filetype(e, AE_IFDIR); archive_entry_set_perm(e, 0755);
        if (archive_write_header(w, e) < ARCHIVE_WARN) rc = S_ERR_WRITE;
        archive_entry_free(e);
        if (rc || (fa.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return rc;
        wchar_t pat[1100]; swprintf(pat, 1100, L"%ls\\*", p);
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) return 0;
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            wchar_t c[1100], cr[1100];
            swprintf(c, 1100, L"%ls\\%ls", p, fd.cFileName); swprintf(cr, 1100, L"%ls/%ls", rel, fd.cFileName);
            rc = zip_add(w, c, cr, outp, partp);
        } while (!rc && FindNextFileW(h, &fd));
        FindClose(h);
        return rc;
    }
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) { archive_entry_free(e); return 0; }
    LARGE_INTEGER sz; GetFileSizeEx(f, &sz);
    archive_entry_set_filetype(e, AE_IFREG); archive_entry_set_perm(e, 0644); archive_entry_set_size(e, sz.QuadPart);
    swprintf(J.cur, 260, L"%ls", rel);
    if (archive_write_header(w, e) < ARCHIVE_WARN) rc = S_ERR_WRITE;
    static char buf[1 << 20];
    while (!rc) {
        DWORD got = 0;
        if (!ReadFile(f, buf, sizeof buf, &got, NULL) || !got) break;
        if (archive_write_data(w, buf, got) < 0) { rc = S_ERR_WRITE; break; }
        J.bytes += got; J.frac = zipTotal ? (double)J.bytes / zipTotal : 0;
        if (J.cancel) rc = S_ERR_CANCEL;
    }
    CloseHandle(f); archive_entry_free(e);
    if (!rc) J.files++;
    return rc;
}

static void stem_of(const wchar_t *path, wchar_t *out, int n) {
    wchar_t p[1040]; wcsncpy(p, path, 1039); p[1039] = 0;
    size_t l = wcslen(p); while (l > 3 && p[l - 1] == L'\\') p[--l] = 0;
    const wchar_t *b = wcsrchr(p, L'\\'); b = b ? b + 1 : p;
    wcsncpy(out, b, n - 1); out[n - 1] = 0;
    DWORD at = GetFileAttributesW(p);
    if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_DIRECTORY)) { wchar_t *d = wcsrchr(out, L'.'); if (d && d != out) *d = 0; }
}
static void parent_of(const wchar_t *path, wchar_t *out) {
    wcscpy(out, path);
    size_t l = wcslen(out); while (l > 3 && out[l - 1] == L'\\') out[--l] = 0;
    wchar_t *s = wcsrchr(out, L'\\'); if (s) *s = 0;
}

typedef struct { int at, len, digit; } Tok;
static int tokenize(const wchar_t *s, Tok *t, int max) {
    int n = 0;
    for (int i = 0; s[i] && n < max;) {
        int al = !!iswalpha(s[i]), dg = !!iswdigit(s[i]);
        if (!al && !dg) { i++; continue; }
        int j = i;
        while (s[j] && (dg ? iswdigit(s[j]) : iswalpha(s[j]))) j++;
        t[n].at = i; t[n].len = j - i; t[n].digit = dg; n++;
        i = j;
    }
    return n;
}
static int tok_eq(const wchar_t *a, int al, const wchar_t *b, int bl) {
    return al == bl && CompareStringOrdinal(a, al, b, bl, TRUE) == CSTR_EQUAL;
}
static int in_list(const wchar_t *w, int l, const wchar_t *const *list) {
    for (int i = 0; list[i]; i++) if (tok_eq(w, l, list[i], (int)wcslen(list[i]))) return 1;
    return 0;
}
static const wchar_t *const NOISE[] = {L"img", L"image", L"dsc", L"dscn", L"dscf", L"pxl", L"vid", L"video", L"mvimg", L"pano", L"mov", L"photo",
    L"pic", L"scan", L"copy", L"копия", L"final", L"new", L"untitled", L"без", L"имени", L"file", L"файл", L"document", L"документ",
    L"снимок", L"экрана", L"screenshot", L"скриншот", L"screen", L"shot", L"capture", L"recording", L"запись", L"новый", L"новая", L"version", L"ver", NULL};
static const wchar_t *const SHOTW[] = {L"screenshot", L"скриншот", L"снимок", L"screen", L"capture", L"截图", L"屏幕截图", NULL};
static const wchar_t *const GENERIC_DIR[] = {L"desktop", L"downloads", L"documents", L"pictures", L"videos", L"music", L"рабочий стол",
    L"загрузки", L"документы", L"изображения", L"видео", L"музыка", L"новая папка", L"new folder", L"temp", L"tmp", L"users",
    L"пользователи", L"onedrive", L"public", L"общие", L"dcim", L"camera", L"100apple", L"download", L"tdata", L"桌面", L"下载", NULL};

static int ext_kind(const wchar_t *p, int isdir) {
    static const wchar_t *const K[] = {
        L".jpg.jpeg.png.heic.heif.webp.gif.bmp.tif.tiff.raw.cr2.cr3.nef.arw.dng.jfif.avif.",
        L".mp4.mov.avi.mkv.webm.m4v.3gp.wmv.mts.m2ts.flv.mpg.mpeg.",
        L".mp3.wav.flac.m4a.ogg.opus.aac.wma.aiff.ape.",
        L".doc.docx.pdf.txt.rtf.odt.md.pages.djvu.epub.fb2.",
        L".xls.xlsx.csv.ods.numbers.",
        L".ppt.pptx.odp.key.",
        L".c.h.cpp.hpp.py.js.ts.html.css.json.java.cs.go.rs.php.rb.sh.bat.ps1.sql.xml.yml.yaml.lua.kt.swift.",
        L".zip.7z.rar.tar.gz.bz2.xz.zst.iso.cab.",
    };
    if (isdir) return 10;
    const wchar_t *d = wcsrchr(p, L'.'), *sl = wcsrchr(p, L'\\');
    if (!d || (sl && d < sl) || wcslen(d) > 9) return 11;
    wchar_t e[16]; swprintf(e, 16, L"%ls.", d); _wcslwr(e);
    for (int i = 0; i < 8; i++) if (wcsstr(K[i], e)) return i;
    return 11;
}
static int valid_ymd(int y, int m, int d) { return y >= 1990 && y <= 2100 && m >= 1 && m <= 12 && d >= 1 && d <= 31; }
static int name_date(const wchar_t *s, Tok *t, int nt) {
    for (int i = 0; i < nt; i++) {
        if (!t[i].digit) continue;
        if (t[i].len == 8) {
            int v = _wtoi(wcsncpy((wchar_t[9]){0}, s + t[i].at, 8));
            if (valid_ymd(v / 10000, v / 100 % 100, v % 100)) return v;
        }
        if (i + 2 < nt && t[i + 1].digit && t[i + 2].digit && t[i + 1].len <= 2 && t[i + 2].len <= 2) {
            wchar_t b[8];
            int x = _wtoi(wcsncpy((wchar_t[8]){0}, s + t[i].at, t[i].len < 7 ? t[i].len : 7));
            int y = _wtoi((swprintf(b, 8, L"%.*ls", t[i + 1].len, s + t[i + 1].at), b));
            int z = _wtoi((swprintf(b, 8, L"%.*ls", t[i + 2].len, s + t[i + 2].at), b));
            if (t[i].len == 4 && valid_ymd(x, y, z)) return x * 10000 + y * 100 + z;
        }
        if (i + 2 < nt && t[i].len <= 2 && t[i + 1].digit && t[i + 1].len <= 2 && t[i + 2].digit && t[i + 2].len == 4) {
            wchar_t b[8];
            int d = _wtoi((swprintf(b, 8, L"%.*ls", t[i].len, s + t[i].at), b));
            int m = _wtoi((swprintf(b, 8, L"%.*ls", t[i + 1].len, s + t[i + 1].at), b));
            int y = _wtoi((swprintf(b, 8, L"%.*ls", 4, s + t[i + 2].at), b));
            if (valid_ymd(y, m, d)) return y * 10000 + m * 100 + d;
        }
    }
    return 0;
}
static int file_date(const wchar_t *p) {
    WIN32_FILE_ATTRIBUTE_DATA fa; FILETIME lf; SYSTEMTIME st;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) return 0;
    if (!FileTimeToLocalFileTime(&fa.ftLastWriteTime, &lf) || !FileTimeToSystemTime(&lf, &st)) return 0;
    return valid_ymd(st.wYear, st.wMonth, st.wDay) ? st.wYear * 10000 + st.wMonth * 100 + st.wDay : 0;
}
static void fmt_date_range(wchar_t *o, int max, int a, int b) {
    int y1 = a / 10000, m1 = a / 100 % 100, d1 = a % 100, y2 = b / 10000, m2 = b / 100 % 100, d2 = b % 100;
    if (A.lang == 0) {
        if (a == b) swprintf(o, max, L"%02d.%02d.%d", d1, m1, y1);
        else if (y1 == y2 && m1 == m2) swprintf(o, max, L"%02d-%02d.%02d.%d", d1, d2, m1, y1);
        else if (y1 == y2) swprintf(o, max, L"%02d.%02d-%02d.%02d.%d", d1, m1, d2, m2, y1);
        else swprintf(o, max, L"%02d.%02d.%d-%02d.%02d.%d", d1, m1, y1, d2, m2, y2);
    } else {
        if (a == b) swprintf(o, max, L"%d-%02d-%02d", y1, m1, d1);
        else if (y1 == y2) swprintf(o, max, L"%d-%02d-%02d - %02d-%02d", y1, m1, d1, m2, d2);
        else swprintf(o, max, L"%d-%02d-%02d - %d-%02d-%02d", y1, m1, d1, y2, m2, d2);
    }
}
static int generic_dir(const wchar_t *full, const wchar_t *name) {
    if (!name[0] || wcschr(name, L':')) return 1;
    if (in_list(name, (int)wcslen(name), GENERIC_DIR)) return 1;
    wchar_t prof[MAX_PATH];
    DWORD k = GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
    if (k && k < MAX_PATH && !_wcsicmp(full, prof)) return 1;
    return 0;
}

void ex_auto_name(wchar_t **paths, int n, wchar_t *out, int max) {
    enum { SN = 64, NT = 32 };
    out[0] = 0;
    if (n <= 0) { wcsncpy(out, L"archive", max); return; }
    if (n == 1) { wchar_t a[260]; stem_of(paths[0], a, 260); wcsncpy(out, a, max - 1); out[max - 1] = 0; goto clean; }
    int ns = n < SN ? n : SN;
    wchar_t (*st)[260] = calloc(ns, sizeof *st);
    Tok (*tk)[NT] = calloc(ns, sizeof *tk);
    int *nt = calloc(ns, sizeof(int));
    for (int i = 0; i < ns; i++) {
        int k = n <= SN ? i : (int)((int64_t)i * n / SN);
        stem_of(paths[k], st[i], 260);
        nt[i] = tokenize(st[i], tk[i], NT);
    }
    int need = (ns * 3 + 3) / 4; if (need < 2) need = 2;
    int best = -1, bestc = 0;
    unsigned char (*ok)[NT] = calloc(ns, sizeof *ok);
    for (int i = 0; i < ns; i++) {
        int c = 0;
        for (int j = 0; j < nt[i]; j++) {
            const wchar_t *w = st[i] + tk[i][j].at; int l = tk[i][j].len;
            if (tk[i][j].digit && !(l == 4 && (w[0] == L'1' || w[0] == L'2'))) continue;
            int cnt = 0;
            for (int q = 0; q < ns; q++) {
                for (int r = 0; r < nt[q]; r++) if (tok_eq(w, l, st[q] + tk[q][r].at, tk[q][r].len)) { cnt++; break; }
            }
            if (cnt >= need) { ok[i][j] = 1; c++; }
        }
        if (c > bestc) { bestc = c; best = i; }
    }
    if (best >= 0) {
        int lo = 0, hi = nt[best] - 1;
        Tok *t = tk[best]; const wchar_t *s = st[best];
        while (lo <= hi && (!ok[best][lo] || in_list(s + t[lo].at, t[lo].len, NOISE) || t[lo].digit)) lo++;
        while (hi >= lo && (!ok[best][hi] || in_list(s + t[hi].at, t[hi].len, NOISE))) hi--;
        int letters = 0, words = 0;
        wchar_t r[200] = L"";
        for (int j = lo; j <= hi && words < 5; j++) {
            if (!ok[best][j]) continue;
            int dup = 0;
            for (int q = lo; q < j; q++) if (ok[best][q] && tok_eq(s + t[q].at, t[q].len, s + t[j].at, t[j].len)) dup = 1;
            if (dup) continue;
            if (!t[j].digit && t[j].len >= 3) letters += t[j].len;
            size_t rl = wcslen(r);
            if (rl + t[j].len + 2 >= 200) break;
            if (rl) wcscat(r, L" ");
            wcsncat(r, s + t[j].at, t[j].len);
            words++;
        }
        if (letters >= 3) { wcsncpy(out, r, max - 1); out[max - 1] = 0; }
    }
    if (!out[0]) {
        wchar_t anc[1040], pi[1040];
        parent_of(paths[0], anc);
        for (int i = 1; i < n; i++) {
            parent_of(paths[i], pi);
            size_t k = 0, lastsep = 0;
            while (anc[k] && pi[k] && towlower(anc[k]) == towlower(pi[k])) { if (anc[k] == L'\\') lastsep = k; k++; }
            if (!(anc[k] == 0 && (pi[k] == 0 || pi[k] == L'\\'))) anc[lastsep] = 0;
            if (lastsep == 0 && anc[k]) { anc[0] = 0; break; }
        }
        int deep = 0;
        size_t al = wcslen(anc);
        for (int i = 0; i < n && al; i++) {
            int d = 0; for (const wchar_t *q = paths[i] + al; *q; q++) d += *q == L'\\' && q[1];
            if (d > deep) deep = d;
        }
        const wchar_t *nm = wcsrchr(anc, L'\\');
        if (al && nm && deep <= 3 && !generic_dir(anc, nm + 1)) { wcsncpy(out, nm + 1, max - 1); out[max - 1] = 0; }
    }
    if (!out[0]) {
        int kc[12] = {0}, shots = 0, d0 = 0, d1 = 0;
        for (int i = 0; i < n; i++) {
            DWORD at = GetFileAttributesW(paths[i]);
            kc[ext_kind(paths[i], at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY))]++;
        }
        for (int i = 0; i < ns; i++) {
            int sh = 0; for (int j = 0; j < nt[i] && !sh; j++) sh = in_list(st[i] + tk[i][j].at, tk[i][j].len, SHOTW);
            shots += sh;
            int k = n <= SN ? i : (int)((int64_t)i * n / SN);
            int d = name_date(st[i], tk[i], nt[i]);
            if (!d) d = file_date(paths[k]);
            if (d) { if (!d0 || d < d0) d0 = d; if (d > d1) d1 = d; }
        }
        int top = 11; for (int k = 0; k < 12; k++) if (kc[k] > kc[top]) top = k;
        const wchar_t *cat;
        if (shots * 4 >= ns * 3 && kc[0] * 4 >= n * 3) cat = L3(L"Скриншоты", L"Screenshots", L"截图");
        else if (kc[top] * 5 >= n * 4) {
            static const wchar_t *const C[12][3] = {
                {L"Фото", L"Photos", L"照片"}, {L"Видео", L"Videos", L"视频"}, {L"Музыка", L"Music", L"音乐"}, {L"Документы", L"Documents", L"文档"},
                {L"Таблицы", L"Spreadsheets", L"表格"}, {L"Презентации", L"Presentations", L"演示文稿"}, {L"Код", L"Code", L"代码"},
                {L"Архивы", L"Archives", L"压缩包"}, {0}, {0}, {L"Папки", L"Folders", L"文件夹"}, {L"Файлы", L"Files", L"文件"}};
            cat = C[top][A.lang < 0 || A.lang > 2 ? 0 : A.lang];
        } else if ((kc[0] + kc[1]) * 5 >= n * 4) cat = L3(L"Фото и видео", L"Photos and videos", L"照片和视频");
        else cat = L3(L"Файлы", L"Files", L"文件");
        if (d0) { wchar_t dr[64]; fmt_date_range(dr, 64, d0, d1); swprintf(out, max, L"%ls %ls", cat, dr); }
        else { wcsncpy(out, cat, max - 1); out[max - 1] = 0; }
    }
    free(st); free(tk); free(nt); free(ok);
clean:
    for (wchar_t *q = out; *q; q++) if (*q < 32 || wcschr(L"<>:\"/\\|?*", *q)) *q = L'_';
    int l = (int)wcslen(out); if (l > 80) out[l = 80] = 0;
    while (l > 0 && (out[l - 1] == L' ' || out[l - 1] == L'.')) out[--l] = 0;
    if (!out[0]) wcsncpy(out, L"archive", max);
}

int ex_pack(wchar_t **paths, int n, const wchar_t *dir, const wchar_t *name, int fmt, int level, wchar_t *outPath, int outMax) {
    if (n < 1) return S_ERR_EMPTY;
    wchar_t nm[300], d[1040];
    wcsncpy(d, dir, 1039); d[1039] = 0;
    size_t dl = wcslen(d); while (dl > 3 && d[dl - 1] == L'\\') d[--dl] = 0;
    if (dl == 3 && d[2] == L'\\') d[2] = 0;
    swprintf(nm, 300, L"%ls%ls", name, fmt == FMT_7Z ? L".7z" : L".zip");
    wchar_t out[1040]; unique(d, nm, 0, out);
    swprintf(J.title, 260, L"%ls", wcsrchr(out, L'\\') + 1);
    zipTotal = 0; for (int i = 0; i < n; i++) walk_size(paths[i]);
    wchar_t part[1060]; swprintf(part, 1060, L"%ls.pxtmp", out);
    struct archive *w = archive_write_new();
    if (level < 0) level = 0;
    if (level > 9) level = 9;
    char opt[128];
    if (fmt == FMT_7Z) {
        archive_write_set_format_7zip(w);
        if (level) snprintf(opt, sizeof opt, "7zip:compression=lzma2,7zip:compression-level=%d", level);
        else snprintf(opt, sizeof opt, "7zip:compression=store");
    } else {
        archive_write_set_format_zip(w);
        if (level) snprintf(opt, sizeof opt, "zip:hdrcharset=UTF-8,zip:compression=deflate,zip:compression-level=%d", level);
        else snprintf(opt, sizeof opt, "zip:hdrcharset=UTF-8,zip:compression=store");
    }
    if (archive_write_set_options(w, opt) < ARCHIVE_WARN) { detail(w); archive_write_free(w); return S_ERR_WRITE; }
    if (archive_write_open_filename_w(w, part) != ARCHIVE_OK) { detail(w); archive_write_free(w); return S_ERR_WRITE; }
    int rc = 0;
    wchar_t (*used)[260] = calloc(256, sizeof *used); int nu = 0;
    for (int i = 0; i < n && !rc; i++) {
        wchar_t p[1040]; wcscpy(p, paths[i]);
        size_t l = wcslen(p); while (l > 3 && p[l - 1] == L'\\') p[--l] = 0;
        const wchar_t *b = wcsrchr(p, L'\\'); b = b ? b + 1 : p;
        if (!b[0] || wcschr(b, L':')) b = L"disk";
        wchar_t rel[300]; wcsncpy(rel, b, 259); rel[259] = 0;
        for (int k = 2; k < 1000; k++) {
            int dup = 0; for (int j = 0; j < nu; j++) if (!_wcsicmp(used[j], rel)) { dup = 1; break; }
            if (!dup) break;
            const wchar_t *dot = (GetFileAttributesW(p) & FILE_ATTRIBUTE_DIRECTORY) ? NULL : wcsrchr(b, L'.');
            if (dot == b) dot = NULL;
            swprintf(rel, 300, L"%.*ls (%d)%ls", dot ? (int)(dot - b) : (int)wcslen(b), b, k, dot ? dot : L"");
        }
        if (nu < 256) wcscpy(used[nu++], rel);
        rc = zip_add(w, p, rel, out, part);
    }
    if (archive_write_close(w) != ARCHIVE_OK && !rc) { rc = S_ERR_WRITE; detail(w); }
    archive_write_free(w);
    free(used);
    if (rc) { DeleteFileW(part); return rc; }
    if (!MoveFileW(part, out)) { DeleteFileW(part); return S_ERR_WRITE; }
    if (outMax > 0) swprintf(outPath, outMax, L"%ls", out);
    swprintf(J.result, 1040, L"%ls", out);
    SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, out, NULL);
    return 0;
}

int ex_zip(wchar_t **paths, int n, wchar_t *outPath, int outMax) {
    if (n < 1) return S_ERR_OPEN;
    wchar_t dir[1040], name[260];
    parent_of(paths[0], dir);
    ex_auto_name(paths, n, name, 260);
    return ex_pack(paths, n, dir, name, FMT_ZIP, A.packLevel, outPath, outMax);
}
