#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <stdio.h>
#include <wctype.h>
#include "app.h"

#define CLS L"Software\\Classes\\"
#define POLKEY L"SOFTWARE\\Policies\\Microsoft\\Windows\\System"
#define POLVAL L"DefaultAssociationsConfiguration"

Ext X[MAXEXT];
int NX;

static int set_str(HKEY root, const wchar_t *key, const wchar_t *name, const wchar_t *val) {
    HKEY k;
    if (RegCreateKeyExW(root, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL)) return 0;
    LONG r = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)val, (DWORD)((wcslen(val) + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
static int set_none(HKEY root, const wchar_t *key, const wchar_t *name) {
    HKEY k;
    if (RegCreateKeyExW(root, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL)) return 0;
    LONG r = RegSetValueExW(k, name, 0, REG_NONE, NULL, 0);
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
static int get_str(HKEY root, const wchar_t *key, const wchar_t *name, wchar_t *out, DWORD cch) {
    DWORD sz = cch * sizeof(wchar_t), t = 0; out[0] = 0;
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, &t, out, &sz)) { out[0] = 0; return 0; }
    return 1;
}
static int key_exists(HKEY root, const wchar_t *key) {
    HKEY k; if (RegOpenKeyExW(root, key, 0, KEY_READ, &k)) return 0;
    RegCloseKey(k); return 1;
}
static void del_value(HKEY root, const wchar_t *key, const wchar_t *name) {
    HKEY h; if (!RegOpenKeyExW(root, key, 0, KEY_SET_VALUE, &h)) { RegDeleteValueW(h, name); RegCloseKey(h); }
}

int ext_valid(const wchar_t *e) {
    if (e[0] != L'.') return 0;
    int n = 0;
    for (const wchar_t *p = e + 1; *p; p++, n++) if (!((*p >= L'a' && *p <= L'z') || (*p >= L'0' && *p <= L'9'))) return 0;
    return n >= 1 && n <= 10;
}
static int ext_find(const wchar_t *e) { for (int i = 0; i < NX; i++) if (!_wcsicmp(X[i].e, e)) return i; return -1; }
static int in_list(const wchar_t *list, const wchar_t *e) {
    size_t n = wcslen(e);
    for (const wchar_t *p = list; (p = StrStrIW(p, e)); p += n)
        if ((p == list || p[-1] == L';') && (p[n] == 0 || p[n] == L';')) return 1;
    return 0;
}
void ext_load(const wchar_t *offList, const wchar_t *customList) {
    NX = 0;
    for (int i = 0; i < NEXT && NX < MAXEXT; i++) { wcscpy(X[NX].e, EXTS[i]); X[NX].on = !in_list(offList, EXTS[i]); X[NX].custom = 0; X[NX].ok = 0; NX++; }
    wchar_t buf[600]; wcsncpy(buf, customList, 599); buf[599] = 0;
    for (wchar_t *ctx = NULL, *t = wcstok_s(buf, L";", &ctx); t; t = wcstok_s(NULL, L";", &ctx)) {
        for (wchar_t *q = t; *q; q++) *q = towlower(*q);
        if (ext_valid(t) && ext_find(t) < 0 && NX < MAXEXT) { wcscpy(X[NX].e, t); X[NX].on = 1; X[NX].custom = 1; X[NX].ok = 0; NX++; }
    }
}
void ext_lists(wchar_t *offList, wchar_t *customList, int n) {
    offList[0] = customList[0] = 0;
    for (int i = 0; i < NX; i++) {
        wchar_t *l = X[i].custom ? customList : !X[i].on ? offList : NULL;
        if (!l || (int)(wcslen(l) + wcslen(X[i].e) + 2) >= n) continue;
        if (l[0]) wcscat(l, L";");
        wcscat(l, X[i].e);
    }
}
int ext_add(const wchar_t *raw) {
    wchar_t e[20]; int k = 0;
    if (raw[0] != L'.') e[k++] = L'.';
    for (const wchar_t *p = raw; *p && k < 19; p++) e[k++] = towlower(*p);
    e[k] = 0;
    if (!ext_valid(e)) return -1;
    int i = ext_find(e);
    if (i >= 0) { X[i].on = 1; return i; }
    if (NX >= MAXEXT) return -2;
    wcscpy(X[NX].e, e); X[NX].on = 1; X[NX].custom = 1; X[NX].ok = 0;
    return NX++;
}
void ext_toggle(int i) {
    if (i < 0 || i >= NX) return;
    if (X[i].custom && X[i].on) { memmove(&X[i], &X[i + 1], sizeof(Ext) * (NX - i - 1)); NX--; return; }
    X[i].on ^= 1;
}

static void remove_ext(const wchar_t *e) {
    wchar_t k[300], prev[260], cur[260];
    swprintf(k, 300, CLS L"%ls\\OpenWithProgids", e);
    del_value(HKEY_CURRENT_USER, k, PROGID);
    swprintf(k, 300, CLS L"%ls", e);
    get_str(HKEY_CURRENT_USER, k, NULL, cur, 260);
    if (!_wcsicmp(cur, PROGID)) {
        if (get_str(HKEY_CURRENT_USER, L"Software\\PixPack\\Prev", e, prev, 260) && prev[0]) set_str(HKEY_CURRENT_USER, k, NULL, prev);
        else del_value(HKEY_CURRENT_USER, k, NULL);
    }
    del_value(HKEY_CURRENT_USER, L"Software\\PixPack\\Capabilities\\FileAssociations", e);
    del_value(HKEY_CURRENT_USER, CLS L"Applications\\PixPack.exe\\SupportedTypes", e);
}

static int registered_exts(wchar_t out[][16], int max) {
    HKEY h; int n = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\PixPack\\Capabilities\\FileAssociations", 0, KEY_READ, &h)) return 0;
    for (DWORD i = 0; n < max; i++) {
        wchar_t name[64]; DWORD cn = 64;
        if (RegEnumValueW(h, i, name, &cn, NULL, NULL, NULL, NULL)) break;
        if (cn < 16) wcscpy(out[n++], name);
    }
    RegCloseKey(h);
    return n;
}

static int progid_keys(HKEY root, const wchar_t *exe) {
    wchar_t v[1200]; int ok = 1;
    ok &= set_str(root, CLS PROGID, NULL, L"PixPack archive");
    swprintf(v, 1200, L"\"%ls\",1", exe);
    ok &= set_str(root, CLS PROGID L"\\DefaultIcon", NULL, v);
    ok &= set_str(root, CLS PROGID L"\\shell", NULL, L"open");
    ok &= set_str(root, CLS PROGID L"\\shell\\open", L"FriendlyAppName", L"PixPack");
    swprintf(v, 1200, L"\"%ls\" \"%%1\"", exe);
    ok &= set_str(root, CLS PROGID L"\\shell\\open\\command", NULL, v);
    return ok;
}

int assoc_register(const wchar_t *exe) {
    wchar_t v[1200], k[300];
    int ok = progid_keys(HKEY_CURRENT_USER, exe);
    swprintf(v, 1200, L"\"%ls\" \"%%1\"", exe);
    ok &= set_str(HKEY_CURRENT_USER, CLS L"Applications\\PixPack.exe\\shell\\open\\command", NULL, v);
    ok &= set_str(HKEY_CURRENT_USER, CLS L"Applications\\PixPack.exe", L"FriendlyAppName", L"PixPack");
    swprintf(v, 1200, L"\"%ls\",1", exe);
    set_str(HKEY_CURRENT_USER, CLS L"Applications\\PixPack.exe\\DefaultIcon", NULL, v);
    ok &= set_str(HKEY_CURRENT_USER, L"Software\\PixPack\\Capabilities", L"ApplicationName", L"PixPack");
    ok &= set_str(HKEY_CURRENT_USER, L"Software\\PixPack\\Capabilities", L"ApplicationDescription", L"Double-click an archive to unpack it right there");
    ok &= set_str(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", L"PixPack", L"Software\\PixPack\\Capabilities");
    static wchar_t old[64][16];
    int no = registered_exts(old, 64);
    for (int j = 0; j < no; j++) { int i = ext_find(old[j]); if (i < 0 || !X[i].on) remove_ext(old[j]); }
    for (int i = 0; i < NX; i++) {
        if (!X[i].on) { remove_ext(X[i].e); continue; }
        const wchar_t *e = X[i].e;
        set_none(HKEY_CURRENT_USER, CLS L"Applications\\PixPack.exe\\SupportedTypes", e);
        ok &= set_str(HKEY_CURRENT_USER, L"Software\\PixPack\\Capabilities\\FileAssociations", e, PROGID);
        swprintf(k, 300, CLS L"%ls\\OpenWithProgids", e);
        ok &= set_none(HKEY_CURRENT_USER, k, PROGID);
        swprintf(k, 300, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\%ls\\UserChoice", e);
        if (key_exists(HKEY_CURRENT_USER, k)) continue;
        wchar_t cur[260]; swprintf(k, 300, CLS L"%ls", e);
        get_str(HKEY_CURRENT_USER, k, NULL, cur, 260);
        if (_wcsicmp(cur, PROGID)) {
            set_str(HKEY_CURRENT_USER, L"Software\\PixPack\\Prev", e, cur);
            ok &= set_str(HKEY_CURRENT_USER, k, NULL, PROGID);
        }
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, NULL, NULL);
    log_add(L"REG", L"registered %d types, ok=%d", NX, ok);
    return ok;
}

void assoc_unregister(void) {
    static wchar_t old[64][16];
    int no = registered_exts(old, 64);
    for (int j = 0; j < no; j++) remove_ext(old[j]);
    for (int i = 0; i < NX; i++) remove_ext(X[i].e);
    RegDeleteTreeW(HKEY_CURRENT_USER, CLS PROGID);
    RegDeleteTreeW(HKEY_CURRENT_USER, CLS L"Applications\\PixPack.exe");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\PixPack");
    del_value(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", L"PixPack");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, NULL, NULL);
    log_add(L"REG", L"unregistered");
}

int assoc_check(const wchar_t *exe) {
    int n = 0;
    for (int i = 0; i < NX; i++) {
        wchar_t got[1040]; DWORD cch = 1040;
        X[i].ok = 0;
        if (AssocQueryStringW(ASSOCF_NOTRUNCATE | ASSOCF_INIT_IGNOREUNKNOWN, ASSOCSTR_EXECUTABLE, X[i].e, L"open", got, &cch) == S_OK)
            X[i].ok = !_wcsicmp(got, exe);
        if (!X[i].ok) {
            cch = 1040;
            if (AssocQueryStringW(ASSOCF_NOTRUNCATE, ASSOCSTR_PROGID, X[i].e, NULL, got, &cch) == S_OK && !_wcsicmp(got, PROGID)) X[i].ok = 1;
        }
        if (X[i].on && X[i].ok) n++;
    }
    return n;
}

static void xml_path(wchar_t *out) {
    wchar_t pd[MAX_PATH] = L"C:\\ProgramData";
    SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, pd);
    swprintf(out, MAX_PATH, L"%ls\\PixPack\\DefaultAssociations.xml", pd);
}
static int xml_build(char *out, int max, wchar_t exts[][16], int n) {
    int k = snprintf(out, max, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<DefaultAssociations>\r\n");
    for (int i = 0; i < n && k < max - 200; i++) {
        char e[32]; WideCharToMultiByte(CP_UTF8, 0, exts[i], -1, e, sizeof e, NULL, NULL);
        k += snprintf(out + k, max - k, "  <Association Identifier=\"%s\" ProgId=\"PixPack.Archive\" ApplicationName=\"PixPack\" />\r\n", e);
    }
    k += snprintf(out + k, max - k, "</DefaultAssociations>\r\n");
    return k;
}

int assoc_policy_state(const wchar_t *exe) {
    wchar_t cur[MAX_PATH], mine[MAX_PATH];
    xml_path(mine);
    if (!get_str(HKEY_LOCAL_MACHINE, POLKEY, POLVAL, cur, MAX_PATH) || !cur[0]) return POL_NONE;
    if (_wcsicmp(cur, mine)) return POL_FOREIGN;
    static wchar_t on[MAXEXT][16]; int n = 0;
    for (int i = 0; i < NX; i++) if (X[i].on) wcscpy(on[n++], X[i].e);
    static char want[8192], have[8192];
    int wl = xml_build(want, sizeof want, on, n);
    HANDLE f = CreateFileW(mine, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return POL_STALE;
    DWORD got = 0; ReadFile(f, have, sizeof have, &got, NULL); CloseHandle(f);
    wchar_t cmd[1200], hk[1200];
    swprintf(cmd, 1200, L"\"%ls\" \"%%1\"", exe);
    get_str(HKEY_LOCAL_MACHINE, CLS PROGID L"\\shell\\open\\command", NULL, hk, 1200);
    if ((int)got != wl || memcmp(have, want, wl) || _wcsicmp(cmd, hk)) return POL_STALE;
    return POL_OURS;
}

int assoc_policy_run(void *parent, const wchar_t *exe, int remove) {
    wchar_t args[1024];
    wcscpy(args, remove ? L"--admin-unpolicy" : L"--admin-policy");
    if (!remove) for (int i = 0; i < NX; i++) if (X[i].on && wcslen(args) < 1000) { wcscat(args, L" "); wcscat(args, X[i].e); }
    SHELLEXECUTEINFOW se = {sizeof se};
    se.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    se.hwnd = (HWND)parent; se.lpVerb = L"runas"; se.lpFile = exe; se.lpParameters = args; se.nShow = SW_HIDE;
    if (!ShellExecuteExW(&se) || !se.hProcess) return -1;
    WaitForSingleObject(se.hProcess, 60000);
    DWORD code = 1; GetExitCodeProcess(se.hProcess, &code);
    CloseHandle(se.hProcess);
    return (int)code;
}

int assoc_admin(int argc, wchar_t **argv, const wchar_t *exe) {
    wchar_t path[MAX_PATH], cur[MAX_PATH];
    xml_path(path);
    get_str(HKEY_LOCAL_MACHINE, POLKEY, POLVAL, cur, MAX_PATH);
    if (!wcscmp(argv[1], L"--admin-unpolicy")) {
        if (cur[0] && !_wcsicmp(cur, path)) del_value(HKEY_LOCAL_MACHINE, POLKEY, POLVAL);
        DeleteFileW(path);
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, CLS PROGID);
        return 0;
    }
    if (cur[0] && _wcsicmp(cur, path)) return 3;
    static wchar_t on[MAXEXT][16]; int n = 0;
    for (int i = 2; i < argc && n < MAXEXT; i++) {
        wchar_t e[16]; wcsncpy(e, argv[i], 15); e[15] = 0;
        for (wchar_t *q = e; *q; q++) *q = towlower(*q);
        if (ext_valid(e)) wcscpy(on[n++], e);
    }
    if (!n) return 4;
    if (!progid_keys(HKEY_LOCAL_MACHINE, exe)) return 5;
    wchar_t dir[MAX_PATH]; wcscpy(dir, path); *wcsrchr(dir, L'\\') = 0;
    CreateDirectoryW(dir, NULL);
    static char xml[8192]; int len = xml_build(xml, sizeof xml, on, n);
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 6;
    DWORD wr = 0; WriteFile(f, xml, len, &wr, NULL); CloseHandle(f);
    if ((int)wr != len) return 6;
    if (!set_str(HKEY_LOCAL_MACHINE, POLKEY, POLVAL, path)) return 7;
    return 0;
}

void assoc_open_settings(void) {
    if ((INT_PTR)ShellExecuteW(NULL, L"open", L"ms-settings:defaultapps?registeredAppUser=PixPack", NULL, NULL, SW_SHOWNORMAL) <= 32)
        ShellExecuteW(NULL, L"open", L"ms-settings:defaultapps", NULL, NULL, SW_SHOWNORMAL);
}

int assoc_zipmenu(const wchar_t *exe, int on) {
    const wchar_t *K = CLS L"AllFilesystemObjects\\shell\\PixPackZip";
    if (!on) { RegDeleteTreeW(HKEY_CURRENT_USER, K); SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL); return 1; }
    wchar_t v[1200];
    int ok = set_str(HKEY_CURRENT_USER, K, L"MUIVerb", T(S_MENU_ZIP));
    swprintf(v, 1200, L"\"%ls\",0", exe);
    ok &= set_str(HKEY_CURRENT_USER, K, L"Icon", v);
    ok &= set_str(HKEY_CURRENT_USER, K, L"MultiSelectModel", L"Player");
    swprintf(v, 1200, L"\"%ls\" --zip \"%%1\"", exe);
    ok &= set_str(HKEY_CURRENT_USER, CLS L"AllFilesystemObjects\\shell\\PixPackZip\\command", NULL, v);
    return ok;
}
