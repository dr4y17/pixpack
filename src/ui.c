#include "app.h"
#include "gfx.h"
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <wctype.h>

App A;

#define C_BG     0x000000
#define C_PANEL  0x0B0603
#define C_GRID   0x1D0F05
#define C_OR     0xFF8A1E
#define C_ORL    0xFFB060
#define C_ORD    0xA0561A
#define C_ORDD   0x4A2608
#define C_GRN    0x4BE65A
#define C_GRNL   0x8CFF96
#define C_GRND   0x0E3A14
#define C_RED    0xFF4B3A
#define C_REDD   0x3A0B07
#define C_YEL    0xFFD23A
#define C_BOX    0x0D0703

enum {
    ID_NONE, ID_MIN, ID_CLOSE, ID_DEFAULT, ID_UNREG, ID_MODE0, ID_MODE1, ID_MODE2,
    ID_SELECT, ID_RECYCLE, ID_ZIPMENU, ID_SOUND, ID_LANG0, ID_LANG1, ID_LANG2,
    ID_PW_OK, ID_PW_CANCEL, ID_PW_FIELD, ID_SETTINGS, ID_ADD, ID_PACK, ID_ZONE, ID_PADD, ID_PCLEAR, ID_PNAME, ID_PFMT0, ID_PFMT1, ID_PDIR, ID_PGO, ID_SLIDER, ID_ROW0, ID_CHIP0 = ID_ROW0 + 12, ID_MAX = ID_CHIP0 + MAXEXT
};

typedef struct { int x, y, w, h, id; } Hit;
static Hit hits[96]; static int nhits;
static float hv[ID_MAX];
static int hoverId, pressId, mx = -1, my = -1;
static double bootT0 = -1, now, okFlash = -10;
static int prevOk = -1, adding;
static wchar_t addBuf[12]; static int addLen;
static int nameFocus, packScroll;

static double clampd(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
static double eoc(double t) { t = clampd(t, 0, 1); t = 1 - t; return 1 - t * t * t; }

static void hit(int x, int y, int w, int h, int id) {
    if (nhits < 96) { hits[nhits].x = x; hits[nhits].y = y; hits[nhits].w = w; hits[nhits].h = h; hits[nhits].id = id; nhits++; }
}
int ui_hit(int x, int y) {
    for (int i = nhits - 1; i >= 0; i--)
        if (x >= hits[i].x && y >= hits[i].y && x < hits[i].x + hits[i].w && y < hits[i].y + hits[i].h) return hits[i].id;
    return 0;
}
int pw_hit(int x, int y) { return ui_hit(x, y); }
static float H(int id) { return id >= 0 && id < ID_MAX ? hv[id] : 0; }

static void hover_step(double dt) {
    for (int i = 0; i < ID_MAX; i++) {
        float tg = i == hoverId ? 1.f : 0.f;
        hv[i] += (tg - hv[i]) * (float)clampd(dt * 14, 0, 1);
    }
}

void ui_set_status(int kind, const wchar_t *fmt, ...) {
    va_list ap; va_start(ap, fmt); vswprintf(A.status, 256, fmt, ap); va_end(ap);
    A.statusKind = kind; A.statusT = now;
}

static void fmt_size(wchar_t *o, int n, uint64_t b) {
    double v = (double)b;
    if (b >= (1ull << 30)) swprintf(o, n, L"%.2f GB", v / (1ull << 30));
    else if (b >= (1ull << 20)) swprintf(o, n, L"%.1f MB", v / (1ull << 20));
    else if (b >= 1024) swprintf(o, n, L"%.0f KB", v / 1024);
    else swprintf(o, n, L"%llu B", (unsigned long long)b);
}
static void ellipsize_w(wchar_t *o, const wchar_t *s, int sc, int maxw) {
    wcscpy(o, s);
    if (g_textw(o, sc) <= maxw) return;
    int n = (int)wcslen(s);
    for (int keep = n - 1; keep > 4; keep--) {
        int a = keep * 3 / 5, b = keep - a;
        wmemcpy(o, s, a); o[a] = 0x2026; wmemcpy(o + a + 1, s + n - b, b); o[a + 1 + b] = 0;
        if (g_textw(o, sc) <= maxw) return;
    }
}

static uint32_t *bgcache; static int bgw, bgh;
static void draw_bg(int w, int h) {
    if (!bgcache || bgw != w || bgh != h) {
        free(bgcache); bgcache = malloc(sizeof(uint32_t) * w * h); bgw = w; bgh = h;
        double cx = w * 0.5, cy = h * 0.35;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            double d = sqrt((x - cx) * (x - cx) / (w * w * 0.36) + (y - cy) * (y - cy) / (h * h * 0.5));
            int glow = (int)(clampd(1 - d, 0, 1) * 34);
            uint32_t c = mixc(C_PANEL, 0x2A1406, glow * 4);
            if ((x % 22) == 11 || (y % 22) == 11) c = mixc(c, C_GRID + 0x080400, 150 + glow);
            bgcache[y * w + x] = c;
        }
    }
    memcpy(G.px, bgcache, sizeof(uint32_t) * w * h);
}

static void checkbox(int x, int y, int on, const wchar_t *txt, int id) {
    float h = H(id);
    uint32_t c = mixc(C_OR, C_ORL, (int)(h * 256));
    g_rect(x, y, 16, 16, 2, c);
    if (on) g_fill(x + 4, y + 4, 8, 8, C_GRN);
    g_text(x + 26, y + 1, txt, 2, on ? c : mixc(C_ORD, C_OR, (int)(h * 256)));
    hit(x - 4, y - 4, 26 + g_textw(txt, 2) + 8, 24, id);
}
static int segment(int x, int y, const wchar_t **items, int n, int sel, int id0) {
    for (int i = 0; i < n; i++) {
        int w = g_textw(items[i], 2) + 18, on = i == sel; float h = H(id0 + i);
        if (on) g_fill(x, y - 4, w, 24, C_OR);
        else g_rect(x, y - 4, w, 24, 2, mixc(C_ORDD, C_ORD, (int)(h * 256)));
        g_text(x + 9, y + 1, items[i], 2, on ? C_BG : mixc(C_ORD, C_OR, (int)(h * 256)));
        hit(x, y - 4, w, 24, id0 + i);
        x += w + 6;
    }
    return x;
}
static void link(int x, int y, const wchar_t *s, uint32_t c, uint32_t ch, int id) {
    uint32_t k = mixc(c, ch, (int)(H(id) * 256));
    g_text(x, y, s, 1, k);
    g_hdash(x, y + 9, g_textw(s, 1), 1, 1000, 0, 0, k);
    hit(x - 4, y - 4, g_textw(s, 1) + 8, 16, id);
}
static void win_buttons(int w) {
    int x = w - 34;
    float h = H(ID_CLOSE);
    if (h > 0.02f) g_fill(x - 4, 8, 26, 24, mixc(C_PANEL, C_RED, (int)(h * 200)));
    g_icon(x + 2, 13, &IC_CLOSE, 2, mixc(C_OR, 0xFFFFFF, (int)(h * 256)));
    hit(x - 4, 8, 26, 24, ID_CLOSE);
    if (w == WIN_W) {
        x -= 30; h = H(ID_MIN);
        if (h > 0.02f) g_fill(x - 4, 8, 26, 24, mixc(C_PANEL, C_ORDD, (int)(h * 256)));
        g_icon(x + 2, 13, &IC_MIN, 2, mixc(C_OR, 0xFFFFFF, (int)(h * 256)));
        hit(x - 4, 8, 26, 24, ID_MIN);
    }
}

void ui_init(void) { font_init(); ui_set_status(ST_INFO, L"%ls", T(S_ST_READY)); }

static void chip(int cx, int cy, int cw, int ch, int i, double t) {
    int on = X[i].on, ok = X[i].ok && on;
    float h = H(ID_CHIP0 + i);
    double fl = clampd(1 - (t - okFlash - i * 0.02) * 2.5, 0, 1);
    uint32_t fg = ok ? C_GRN : on ? C_OR : C_ORDD, bg = ok ? C_GRND : C_BOX, tc = ok ? C_GRNL : on ? C_OR : C_ORD;
    if (fl > 0 && ok) bg = mixc(bg, C_GRNL, (int)(fl * 160));
    bg = mixc(bg, on ? fg : C_ORDD, (int)(h * 70));
    g_fill(cx, cy, cw, ch, bg);
    if (on) g_rect(cx, cy, cw, ch, 2, mixc(fg, 0xFFFFFF, (int)(h * 50)));
    else { g_hdash(cx, cy, cw, 2, 4, 3, 0, fg); g_hdash(cx, cy + ch - 2, cw, 2, 4, 3, 0, fg); g_vdash(cx, cy, ch, 2, 4, 3, 0, fg); g_vdash(cx + cw - 2, cy, ch, 2, 4, 3, 0, fg); }
    wchar_t up[16]; int k = 0; for (const wchar_t *p = X[i].e + 1; *p && k < 15; p++) up[k++] = towupper(*p); up[k] = 0;
    g_textc(cx + cw / 2, cy + 7, up, 1, tc);
    if (X[i].custom && h > 0.3f) g_icon(cx + cw - 9, cy + 3, &IC_CLOSE, 1, C_RED);
    hit(cx, cy, cw, ch, ID_CHIP0 + i);
}

static void panel_assoc(int x0, int y0, double t) {
    int pw = WIN_W - 2 * x0;
    g_rect(x0, y0, pw, 222, 2, C_OR);
    int all = A.nOn > 0 && A.nOk == A.nOn;
    if (prevOk >= 0 && A.nOk > prevOk) { okFlash = t; plat_beep(1); }
    prevOk = A.nOk;
    wchar_t s[96];
    g_text(x0 + 14, y0 + 14, T(S_ASSOC), 2, C_ORD);
    swprintf(s, 96, L"%d/%d", A.nOk, A.nOn);
    int lx = x0 + 14 + g_textw(T(S_ASSOC), 2) + 12;
    g_textb(lx, y0 + 14, s, 2, all ? C_GRN : A.nOk ? C_YEL : C_RED);
    g_text(lx + g_textw(s, 2) + 12, y0 + 14, all ? T(S_ASSOC_ALL) : T(S_ASSOC_SOME), 2, all ? C_GRN : C_OR);
    int cw = 62, ch = 22, gx = 7, cols = 8;
    int gxw = cols * cw + (cols - 1) * gx, cx0 = x0 + (pw - gxw) / 2;
    for (int i = 0; i <= NX && i < MAXEXT + 1; i++) {
        int cx = cx0 + (i % cols) * (cw + gx), cy = y0 + 44 + (i / cols) * (ch + 6);
        double ap = eoc((t - bootT0 - 0.05 - i * 0.02) * 5);
        if (ap <= 0) continue;
        int a = G.a; G.a = (int)(255 * ap);
        if (i < NX) chip(cx, cy, cw, ch, i, t);
        else if (NX < MAXEXT) {
            float h = H(ID_ADD);
            if (adding) {
                g_fill(cx, cy, cw, ch, C_BOX); g_rect(cx, cy, cw, ch, 2, C_YEL);
                wchar_t b[16]; swprintf(b, 16, L".%ls", addBuf);
                for (wchar_t *q = b; *q; q++) *q = towupper(*q);
                int tw = g_textw(b, 1);
                g_text(cx + 6, cy + 7, b, 1, C_YEL);
                if (((int)(t * 2.5)) & 1) g_fill(cx + 7 + tw, cy + 5, 2, 12, C_YEL);
            } else {
                g_fill(cx, cy, cw, ch, mixc(C_BOX, C_ORDD, (int)(h * 256)));
                g_hdash(cx, cy, cw, 2, 2, 2, 0, C_ORD); g_hdash(cx, cy + ch - 2, cw, 2, 2, 2, 0, C_ORD);
                g_vdash(cx, cy, ch, 2, 2, 2, 0, C_ORD); g_vdash(cx + cw - 2, cy, ch, 2, 2, 2, 0, C_ORD);
                g_icon(cx + cw / 2 - 7, cy + 4, &IC_PLUS, 2, mixc(C_ORD, C_ORL, (int)(h * 256)));
            }
            hit(cx, cy, cw, ch, ID_ADD);
        }
        G.a = a;
    }
    int hy = y0 + 44 + 4 * (ch + 6) + 2;
    g_text(x0 + 16, hy, T(S_TYPES_HINT), 1, C_ORDD + 0x201008);
    link(x0 + pw - 16 - g_textw(T(S_WIN_SETTINGS), 1), hy, T(S_WIN_SETTINGS), C_ORD, C_ORL, ID_SETTINGS);
    int by = y0 + 176, bw = pw - 28, bx = x0 + 14, bh = 34;
    float h = H(ID_DEFAULT);
    int press = pressId == ID_DEFAULT && hoverId == ID_DEFAULT;
    by += press;
    if (all || (A.pol == POL_OURS && !A.polBusy)) {
        uint32_t c = all ? C_GRN : C_YEL, d = all ? C_GRND : 0x2A2206;
        const wchar_t *txt = all ? T(S_DEFAULT_OK) : T(S_PENDING);
        g_fill(bx, by, bw, bh, mixc(d, c, (int)(h * 60)));
        g_rect(bx, by, bw, bh, 2, c);
        int tw = g_textw(txt, 2) + 26;
        g_icon(bx + (bw - tw) / 2, by + 11, &IC_CHECK, 2, all ? C_GRNL : C_YEL);
        g_text(bx + (bw - tw) / 2 + 26, by + 9, txt, 2, all ? C_GRNL : C_YEL);
    } else {
        double p = 0.5 + 0.5 * sin(t * 4);
        const wchar_t *txt = A.polBusy ? T(S_ST_UAC) : A.pol == POL_STALE ? T(S_APPLY) : T(S_MAKE_DEFAULT);
        g_fill(bx, by, bw, bh, A.polBusy ? C_ORD : mixc(C_OR, C_ORL, (int)(h * 200 + p * 40)));
        g_textc(bx + bw / 2, by + 9, txt, 2, C_BG);
        g_hdash(bx + 4, by + bh - 4, bw - 8, 2, 4, 4, (int)(t * 30), mixc(C_OR, C_BG, 120));
    }
    hit(bx, by - press, bw, bh, ID_DEFAULT);
}

static void panel_opts(int x0, int y0) {
    int pw = WIN_W - 2 * x0;
    g_rect(x0, y0, pw, 190, 2, C_OR);
    int y = y0 + 18;
    g_text(x0 + 14, y + 1, T(S_MODE), 2, C_ORD);
    const wchar_t *md[3] = {T(S_MODE_SMART), T(S_MODE_FOLDER), T(S_MODE_HERE)};
    segment(x0 + 24 + g_textw(T(S_MODE), 2), y, md, 3, A.mode, ID_MODE0);
    const wchar_t *lg[3] = {L"RU", L"EN", L"中文"};
    int lw = 0; for (int i = 0; i < 3; i++) lw += g_textw(lg[i], 2) + 24;
    segment(x0 + pw - 14 - lw + 6, y, lg, 3, A.lang, ID_LANG0);
    y += 26;
    g_text(x0 + 14, y, T(S_MODE_HINT0 + A.mode), 1, C_ORD);
    y += 16;
    g_hdash(x0 + 14, y, pw - 28, 2, 2, 4, 0, C_ORDD);
    y += 12;
    checkbox(x0 + 18, y, A.select, T(S_OPT_SELECT), ID_SELECT); y += 26;
    checkbox(x0 + 18, y, A.recycle, T(S_OPT_RECYCLE), ID_RECYCLE); y += 26;
    checkbox(x0 + 18, y, A.zipMenu, T(S_OPT_ZIPMENU), ID_ZIPMENU); y += 26;
    checkbox(x0 + 18, y, A.sound, T(S_OPT_SOUND), ID_SOUND);
    if (A.firstDone) link(x0 + pw - 16 - g_textw(T(S_UNREG), 1), y + 4, T(S_UNREG), C_ORD, C_RED, ID_UNREG);
}

static int level_step(int l) { return l == 0 ? 0 : l <= 7 ? 1 : 2; }
#define ROWS 7
static void ants(int x, int y, int w, int h, int ph, uint32_t c) {
    g_hdash(x, y, w, 2, 6, 4, ph, c); g_hdash(x, y + h - 2, w, 2, 6, 4, -ph, c);
    g_vdash(x, y, h, 2, 6, 4, -ph, c); g_vdash(x + w - 2, y, h, 2, 6, 4, ph, c);
}
static void panel_pack(int x0, int y0, double t) {
    int pw = WIN_W - 2 * x0, zh = 206, busy = A.packBusy;
    wchar_t e[300], sz[32], s[128];
    plat_pack_lock(1);
    int n = NPK;
    float hz = H(ID_ZONE);
    if (!n) {
        ants(x0, y0, pw, zh, (int)(t * 12), mixc(C_ORD, C_OR, (int)(hz * 256)));
        if (hz > 0.02f) { int a = G.a; G.a = (int)(hz * 60); g_fill(x0 + 2, y0 + 2, pw - 4, zh - 4, C_ORDD); G.a = a; }
        int bob = (int)lround(sin(t * 2.2) * 4);
        g_icon(x0 + pw / 2 - 22, y0 + 38 + bob, &IC_INBOX, 5, mixc(C_ORD, C_OR, (int)(hz * 256)));
        g_textc(x0 + pw / 2, y0 + 112, T(S_PACK_DROP), 2, C_OR);
        g_textc(x0 + pw / 2, y0 + 138, T(S_PACK_DROP2), 1, C_ORD);
        hit(x0, y0, pw, zh, ID_ZONE);
    } else {
        ants(x0, y0, pw, zh, busy ? 0 : (int)(t * 6), C_ORDD + 0x100800);
        if (packScroll > n - ROWS) packScroll = n - ROWS;
        if (packScroll < 0) packScroll = 0;
        for (int r = 0; r < ROWS; r++) {
            int i = packScroll + r;
            if (i >= n) break;
            int ry = y0 + 8 + r * 24, id = ID_ROW0 + r;
            float h = busy ? 0 : H(id);
            if (h > 0.02f) g_fill(x0 + 6, ry, pw - 12, 22, mixc(C_PANEL, C_ORDD, (int)(h * 200)));
            const wchar_t *b = wcsrchr(PK[i].path, L'\\');
            b = b ? b + 1 : PK[i].path;
            g_icon(x0 + 14, ry + 4, PK[i].dir ? &IC_FOLDER : &IC_FILE, 2, PK[i].dir ? C_YEL : C_OR);
            ellipsize_w(e, b, 2, pw - 170);
            g_text(x0 + 40, ry + 3, e, 2, C_ORL);
            if (PK[i].size >= 0) fmt_size(sz, 32, (uint64_t)PK[i].size);
            else wcscpy(sz, L"...");
            g_textr(x0 + pw - 40, ry + 7, sz, 1, C_ORD);
            if (h > 0.3f) g_icon(x0 + pw - 28, ry + 4, &IC_CLOSE, 2, C_RED);
            if (!busy) hit(x0 + 6, ry, pw - 12, 22, id);
        }
        if (n > ROWS) {
            int lh = ROWS * 24, th = lh * ROWS / n;
            if (th < 12) th = 12;
            int ty = y0 + 8 + (lh - th) * packScroll / (n - ROWS);
            g_fill(x0 + pw - 8, y0 + 8, 2, lh, C_ORDD);
            g_fill(x0 + pw - 8, ty, 2, th, C_OR);
        }
        int fy = y0 + zh - 26;
        g_hdash(x0 + 10, fy - 6, pw - 20, 2, 2, 4, 0, C_ORDD);
        fmt_size(sz, 32, (uint64_t)A.packTotal);
        swprintf(s, 128, L"%d %ls  %ls%ls", n, T(S_PACK_ITEMS), sz, A.packPending ? L"+" : L"");
        g_text(x0 + 14, fy + 4, s, 1, C_OR);
        if (!busy) {
            int lx = x0 + pw - 14 - g_textw(T(S_PACK_CLEAR), 1);
            link(lx, fy + 4, T(S_PACK_CLEAR), C_ORD, C_RED, ID_PCLEAR);
            lx -= g_textw(T(S_PACK_ADD), 1) + 20;
            link(lx, fy + 4, T(S_PACK_ADD), C_GRN, C_GRNL, ID_PADD);
        }
    }
    plat_pack_lock(0);

    int y = y0 + zh + 16;
    g_text(x0, y + 7, T(S_PACK_NAME), 2, C_ORD);
    int ix = x0 + 74, iw = pw - 74 - 120, ih = 30;
    const wchar_t *ext = A.packFmt == FMT_7Z ? L".7Z" : L".ZIP";
    uint32_t bc = nameFocus ? C_YEL : mixc(C_ORD, C_OR, (int)(H(ID_PNAME) * 256));
    g_fill(ix, y, iw, ih, C_BOX);
    g_rect(ix, y, iw, ih, 2, bc);
    int ew = g_textw(ext, 2);
    g_text(ix + iw - 10 - ew, y + 8, ext, 2, C_ORDD + 0x201008);
    int maxw = iw - 30 - ew;
    if (A.packName[0]) {
        const wchar_t *v = A.packName;
        while (g_textw(v, 2) > maxw && v[1]) v++;
        g_text(ix + 10, y + 8, v, 2, C_ORL);
        if (nameFocus && ((int)(t * 2.5)) & 1) g_fill(ix + 11 + g_textw(v, 2), y + 6, 2, 18, C_YEL);
    } else {
        ellipsize_w(e, n ? A.packAuto : T(S_PACK_AUTOHINT), n ? 2 : 1, maxw);
        g_text(ix + 10, y + (n ? 8 : 12), e, n ? 2 : 1, C_ORD);
        if (nameFocus && ((int)(t * 2.5)) & 1) g_fill(ix + 9, y + 6, 2, 18, C_YEL);
    }
    hit(ix, y, iw, ih, ID_PNAME);
    const wchar_t *fm[2] = {L"ZIP", L"7Z"};
    segment(ix + iw + 12, y + 5, fm, 2, A.packFmt, ID_PFMT0);

    y += 44;
    g_text(x0, y + 1, T(S_PACK_WHERE), 2, C_ORD);
    ellipsize_w(e, A.packDir[0] ? A.packDir : L"-", 1, pw - 74 - g_textw(T(S_PACK_CHANGE), 1) - 30);
    g_text(ix, y + 5, e, 1, A.packDirCustom ? C_ORL : C_OR);
    if (!busy) link(x0 + pw - g_textw(T(S_PACK_CHANGE), 1) - 2, y + 5, T(S_PACK_CHANGE), C_GRN, C_GRNL, ID_PDIR);

    y += 30;
    g_text(x0, y, T(S_PACK_LEVEL), 2, C_ORD);
    {
        int64_t est = 0;
        int ok = n && plat_pack_estimate(&est);
        if (ok) {
            wchar_t es[32]; fmt_size(es, 32, (uint64_t)est);
            int pct = A.packTotal > 0 ? (int)lround(100.0 * est / A.packTotal) : 100;
            if (pct > 100) pct = 100;
            swprintf(s, 128, L"~ %ls  (%d%%)", es, pct);
            g_textr(x0 + pw, y, s, 2, pct < 90 ? C_GRN : C_OR);
        } else if (n) {
            int k = ((int)(t * 4)) % 4;
            swprintf(s, 128, L"~ %.*ls", k, L"...");
            g_text(x0 + pw - g_textw(L"~ ...", 2), y, s, 2, C_ORD);
        }
        int bx0 = x0, bw0 = pw, by0 = y + 24, bh0 = 28, step = level_step(A.packLevel);
        int fillw = (bw0 - 8) * (step + 1) / 3;
        g_fillch(bx0, by0, bw0, bh0, 6, 0x120903);
        for (int yy = 0; yy < bh0 - 8; yy++)
            for (int xx = 0; xx < fillw; xx++) {
                int ph = (int)(t * 18) * (busy ? 0 : 1);
                uint32_t c = ((xx + yy + 1000 - ph) / 12) & 1 ? 0x5A2E08 : (busy ? C_ORD : C_OR);
                g_px(bx0 + 4 + xx, by0 + 4 + yy, c);
            }
        for (int k = 1; k < 3; k++) g_fill(bx0 + 4 + (bw0 - 8) * k / 3 - 1, by0 + 2, 2, bh0 - 4, 0x120903);
        float hs = H(ID_SLIDER) > 0 || pressId == ID_SLIDER ? 1.f : 0.f;
        g_framech(bx0, by0, bw0, bh0, 2, 6, busy ? C_ORD : mixc(C_OR, C_ORL, (int)(hs * 256)));
        static const int lbl[3] = {S_PACK_STORE, S_PACK_NORMAL, S_PACK_MAX};
        for (int k = 0; k < 3; k++) {
            int cx = bx0 + 4 + (bw0 - 8) * (2 * k + 1) / 6;
            g_textc(cx, by0 + bh0 + 6, T(lbl[k]), 1, k == step ? C_ORL : C_ORDD + 0x201008);
        }
        if (!busy) hit(bx0, by0 - 4, bw0, bh0 + 22, ID_SLIDER);
    }
    y += 74;
    int bx = x0, bw = pw, bh = 44;
    float h = H(ID_PGO);
    int press = pressId == ID_PGO && hoverId == ID_PGO;
    if (busy) {
        double f = clampd(J.frac, 0, 1);
        g_fill(bx, y, bw, bh, C_BOX);
        g_fill(bx, y, (int)(bw * f), bh, mixc(C_ORD, C_OR, (int)(128 + 100 * sin(t * 6))));
        g_rect(bx, y, bw, bh, 2, C_OR);
        swprintf(s, 128, L"%ls %d%%  -  %ls", T(S_PACK_RUN), (int)(f * 100), T(S_PW_CANCEL));
        g_textc(bx + bw / 2, y + 14, s, 2, 0xFFFFFF);
    } else {
        uint32_t c = n ? mixc(C_OR, C_ORL, (int)(h * 220)) : C_ORDD;
        g_fill(bx, y + press, bw, bh, c);
        int tw = g_textw(T(S_PACK_GO), 3) + 34;
        g_icon(bx + (bw - tw) / 2, y + press + 13, &IC_ZIP, 2, n ? C_BG : C_ORD);
        g_text(bx + (bw - tw) / 2 + 34, y + press + 10, T(S_PACK_GO), 3, n ? C_BG : C_ORD);
    }
    hit(bx, y, bw, bh, ID_PGO);
}

void ui_frame(double t, double dt) {
    now = t;
    if (bootT0 < 0) bootT0 = t;
    nhits = 0;
    hover_step(dt);
    draw_bg(WIN_W, WIN_H);
    g_rect(0, 0, WIN_W, WIN_H, 2, C_OR);
    g_icon(16, 12, &IC_ZIP, 3, C_OR);
    g_textb(54, 10, APP_NAME, 3, C_OR);
    win_buttons(WIN_W);
    {
        const wchar_t *bt = A.packOpen ? T(S_BACK) : T(S_PACK_BTN);
        const Icon *ic = A.packOpen ? &IC_BACK : &IC_ZIP;
        int bw = g_textw(bt, 2) + 46, bx = WIN_W - 84 - bw, by = 8;
        float h = H(ID_PACK);
        uint32_t c = A.packOpen ? C_OR : mixc(C_OR, C_ORL, (int)(h * 256));
        if (A.packOpen) g_fill(bx, by, bw, 26, mixc(C_BOX, C_ORDD, (int)(h * 256)));
        else g_fill(bx, by, bw, 26, mixc(C_ORDD, C_ORD, (int)(h * 200)));
        g_rect(bx, by, bw, 26, 2, c);
        g_icon(bx + 10, by + (26 - ic->h * 2) / 2, ic, 2, c);
        g_text(bx + 34, by + 6, bt, 2, A.packOpen ? C_OR : C_ORL);
        hit(bx, by, bw, 26, ID_PACK);
    }
    if (A.packOpen) panel_pack(16, 48, t);
    else { panel_assoc(16, 48, t); panel_opts(16, 282); }
    int sy = WIN_H - 34;
    g_hdash(16, sy - 4, WIN_W - 32, 2, 2, 4, 0, C_ORDD);
    uint32_t sc = A.statusKind == ST_OK ? C_GRN : A.statusKind == ST_WARN ? C_YEL : A.statusKind == ST_ERR ? C_RED : C_OR;
    double sa = eoc((t - A.statusT) * 4);
    int a = G.a; G.a = (int)(255 * sa);
    g_fill(18, sy + 8, 8, 8, sc);
    wchar_t e[256]; ellipsize_w(e, A.status, 1, WIN_W - 60 - (A.packOpen ? 0 : g_textw(T(S_DROP), 1) + 20));
    g_text(34, sy + 8, e, 1, sc);
    G.a = a;
    if (!A.packOpen) g_textr(WIN_W - 18, sy + 8, T(S_DROP), 1, C_ORDD + 0x201008);
}

static void slider_set(int x) {
    int bx = 16 + 4, bw = WIN_W - 32 - 8;
    int k = (x - bx) * 3 / bw;
    if (k < 0) k = 0;
    if (k > 2) k = 2;
    static const int LV[3] = {0, 6, 9};
    if (LV[k] != A.packLevel) { A.packLevel = LV[k]; plat_beep(3); }
}
void ui_mouse_move(int x, int y) {
    mx = x; my = y; hoverId = ui_hit(x, y);
    if (pressId == ID_SLIDER && !A.packBusy) slider_set(x);
}
void ui_mouse_down(int x, int y) {
    pressId = ui_hit(x, y);
    if (pressId == ID_SLIDER) slider_set(x);
}
void ui_mouse_up(int x, int y) {
    int id = ui_hit(x, y), p = pressId; pressId = 0;
    if (p == ID_SLIDER) { plat_save_settings(); return; }
    if (adding && id != ID_ADD) adding = 0;
    if (nameFocus && id != ID_PNAME) nameFocus = 0;
    if (!id || id != p) return;
    switch (id) {
    case ID_CLOSE: plat_close(); break;
    case ID_MIN: plat_minimize(); break;
    case ID_DEFAULT:
        if (A.polBusy) break;
        if (A.nOn > 0 && A.nOk == A.nOn && A.pol != POL_STALE) { ui_set_status(ST_OK, L"%ls", T(S_ST_READY)); break; }
        if (A.pol == POL_OURS) { ui_set_status(ST_WARN, L"%ls", T(S_ST_POL_OK)); break; }
        plat_make_default();
        break;
    case ID_SETTINGS: plat_open_settings(); break;
    case ID_PACK: A.packOpen ^= 1; adding = 0; nameFocus = 0; if (!A.packBusy) ui_set_status(ST_INFO, L"%ls", A.packOpen ? T(S_PACK_AUTOHINT) : T(S_ST_READY)); break;
    case ID_ZONE: case ID_PADD: plat_pack_pick_files(); break;
    case ID_PCLEAR: plat_pack_clear(); packScroll = 0; break;
    case ID_PNAME: if (!A.packBusy) nameFocus = 1; break;
    case ID_PFMT0: case ID_PFMT1: A.packFmt = id - ID_PFMT0; plat_save_settings(); plat_beep(3); break;
    case ID_PDIR: plat_pack_pick_dir(); break;
    case ID_PGO: if (A.packBusy) plat_pack_cancel(); else { nameFocus = 0; plat_pack_build(); } break;
    case ID_ADD:
        if (!adding) { adding = 1; addLen = 0; addBuf[0] = 0; }
        break;
    case ID_UNREG: plat_unregister(); break;
    case ID_MODE0: case ID_MODE1: case ID_MODE2: A.mode = id - ID_MODE0; plat_save_settings(); plat_beep(3); break;
    case ID_LANG0: case ID_LANG1: case ID_LANG2:
        A.lang = id - ID_LANG0; plat_save_settings();
        if (A.zipMenu && A.firstDone) plat_set_zipmenu(1);
        ui_set_status(ST_INFO, L"%ls", T(S_ST_READY)); break;
    case ID_SELECT: A.select ^= 1; plat_save_settings(); break;
    case ID_RECYCLE: A.recycle ^= 1; plat_save_settings(); break;
    case ID_ZIPMENU: plat_set_zipmenu(!A.zipMenu); break;
    case ID_SOUND: A.sound ^= 1; plat_save_settings(); plat_beep(1); break;
    default:
        if (id >= ID_ROW0 && id < ID_ROW0 + ROWS) { plat_pack_remove(packScroll + id - ID_ROW0); hoverId = 0; }
        else if (id >= ID_CHIP0 && id < ID_CHIP0 + NX) { ext_toggle(id - ID_CHIP0); plat_ext_changed(); plat_beep(3); }
    }
}
static void add_commit(void) {
    adding = 0;
    if (!addLen) return;
    int r = ext_add(addBuf);
    if (r == -1) { ui_set_status(ST_ERR, L"%ls", T(S_ST_BADEXT)); plat_beep(2); return; }
    if (r == -2) { ui_set_status(ST_ERR, L"%ls", T(S_ST_FULL)); plat_beep(2); return; }
    plat_ext_changed();
    ui_set_status(ST_OK, L"%ls: %ls", T(S_ST_ADDED), X[r].e);
    plat_beep(1);
}
void ui_key(int vk) {
    if (adding) {
        if (vk == 0x0D) add_commit();
        else if (vk == 0x1B) adding = 0;
        else if (vk == 0x08 && addLen) addBuf[--addLen] = 0;
        return;
    }
    if (nameFocus) {
        int l = (int)wcslen(A.packName);
        if (vk == 0x0D) { nameFocus = 0; plat_pack_build(); }
        else if (vk == 0x1B) nameFocus = 0;
        else if (vk == 0x08 && l) A.packName[l - 1] = 0;
        return;
    }
    if (vk == 0x1B) { if (A.packOpen) A.packOpen = 0; else plat_close(); }
    if (vk == 0x0D && A.packOpen && !A.packBusy) plat_pack_build();
}
void ui_wheel(int d) {
    if (A.packOpen) packScroll -= d / 40;
}
static void name_put(wchar_t c) {
    int l = (int)wcslen(A.packName);
    if (c < 32 || wcschr(L"<>:\"/\\|?*", c) || l >= 80) return;
    if (!l && (c == L' ' || c == L'.')) return;
    A.packName[l] = c; A.packName[l + 1] = 0;
}
void ui_char(int ch) {
    if (nameFocus) {
        if (ch == 22) { wchar_t b[96]; plat_clip_text(b, 96); for (wchar_t *p = b; *p; p++) name_put(*p); }
        else if (ch >= 32) name_put((wchar_t)ch);
        return;
    }
    if (!adding) return;
    if (ch == L'.' && !addLen) return;
    wchar_t c = towlower((wchar_t)ch);
    if (((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9')) && addLen < 10) { addBuf[addLen++] = c; addBuf[addLen] = 0; }
}

void pw_mouse_move(int x, int y) { mx = x; my = y; hoverId = ui_hit(x, y); }
void pw_mouse_up(int x, int y) {
    int id = ui_hit(x, y);
    if (id == ID_CLOSE || id == ID_PW_CANCEL) plat_job_close();
    else if (id == ID_PW_OK) plat_pass_submit(1);
}

static void small_button(int x, int y, const wchar_t *s, int id, uint32_t c, int filled) {
    int w = g_textw(s, 1) + 18; float h = H(id);
    x -= w;
    if (filled) g_fill(x, y, w, 20, mixc(c, 0xFFFFFF, (int)(h * 60)));
    else { g_fill(x, y, w, 20, mixc(C_BOX, c, (int)(h * 70))); g_rect(x, y, w, 20, 2, c); }
    g_text(x + 9, y + 6, s, 1, filled ? C_BG : c);
    hit(x, y, w, 20, id);
}

static void countdown(uint32_t c) {
    if (J.closeAt <= 0 || J.closeLen <= 0) return;
    double r = clampd((J.closeAt - now) / J.closeLen, 0, 1);
    int w = (int)((PW_W - 4) * r);
    g_fill(2, PW_H - 4, w, 2, J.hover ? mixc(c, C_BG, 120) : c);
}

void pw_frame(double t, double dt) {
    now = t;
    if (bootT0 < 0) bootT0 = t;
    nhits = 0;
    hover_step(dt);
    draw_bg(PW_W, PW_H);
    int st = J.state;
    uint32_t fg = st == PS_DONE ? C_GRN : st == PS_ERR ? C_RED : st == PS_PASS ? C_YEL : C_OR;
    g_rect(0, 0, PW_W, PW_H, 2, fg);
    g_icon(14, 14, J.kind == JOB_ZIP ? &IC_ZIP : &IC_UNPACK, 2, fg);
    const wchar_t *head = st == PS_DONE ? T(J.kind == JOB_ZIP ? S_PW_DONE_ZIP : S_PW_DONE)
                        : st == PS_ERR ? T(S_ERR_CORRUPT) : T(J.kind == JOB_ZIP ? S_PW_ZIP : S_PW_EXTRACT);
    if (st == PS_ERR) head = J.cur;
    g_text(40, 12, head, 1, fg);
    wchar_t e[300]; ellipsize_w(e, J.title, 2, PW_W - 90);
    g_text(40, 23, e, 2, st == PS_ERR ? C_ORL : C_ORL);
    win_buttons(PW_W);

    int bx = 14, by = 50, bw = PW_W - 28, bh = 22;
    if (st == PS_PASS) {
        g_text(bx, by - 4, J.passWrong ? T(S_PW_PASS_WRONG) : T(S_PW_PASS), 1, J.passWrong ? C_RED : C_YEL);
        g_fill(bx, by + 8, bw, 26, C_BOX);
        g_rect(bx, by + 8, bw, 26, 2, C_YEL);
        int px = bx + 10;
        for (int i = 0; i < J.passLen && px < bx + bw - 20; i++, px += 12) g_fill(px, by + 17, 8, 8, C_YEL);
        if (((int)(t * 2.5)) & 1) g_fill(px, by + 14, 2, 14, C_YEL);
        hit(bx, by + 8, bw, 26, ID_PW_FIELD);
        small_button(PW_W - 14, PW_H - 32, T(S_PW_OK), ID_PW_OK, C_YEL, 1);
        small_button(PW_W - 14 - g_textw(T(S_PW_OK), 1) - 26, PW_H - 32, T(S_PW_CANCEL), ID_PW_CANCEL, C_ORD, 0);
        return;
    }
    double f = clampd(J.frac, 0, 1);
    if (st == PS_DONE) f = 1;
    g_rect(bx, by, bw, bh, 2, fg);
    int cells = (bw - 8) / 8, full = (int)(f * cells + 0.5);
    for (int i = 0; i < cells; i++) {
        uint32_t c = i < full ? fg : mixc(C_BOX, fg, 26);
        if (st == PS_RUN && i < full) {
            double w = sin(t * 9 - i * 0.35);
            if (w > 0.85) c = mixc(fg, 0xFFFFFF, 110);
        }
        if (st == PS_RUN && i == full && ((int)(t * 8) & 1)) c = mixc(C_BOX, fg, 120);
        g_fill(bx + 4 + i * 8, by + 4, 6, bh - 8, c);
    }
    wchar_t s[128], sz[32];
    if (st == PS_ERR) {
        ellipsize_w(e, J.msg[0] ? J.msg : J.title, 1, PW_W - 120);
        g_text(bx, by + 34, e, 1, C_ORD);
        small_button(PW_W - 14, PW_H - 32, T(S_PW_CLOSE), ID_PW_CANCEL, C_RED, 1);
        countdown(fg);
        return;
    }
    const wchar_t *cur = st == PS_DONE ? J.result : J.cur;
    const wchar_t *b = wcsrchr(cur, L'\\'); if (st == PS_DONE && b) cur = b + 1;
    ellipsize_w(e, cur, 1, PW_W - 100);
    g_text(bx, by + 32, e, 1, st == PS_DONE ? C_GRNL : C_ORD);
    swprintf(s, 128, L"%d%%", (int)(f * 100));
    g_textr(bx + bw, by + 30, s, 2, fg);
    fmt_size(sz, 32, J.bytes);
    double el = (st == PS_DONE ? J.tEnd : t) - J.t0;
    if (el > 0.4 && st == PS_RUN) {
        wchar_t sp[32]; fmt_size(sp, 32, (uint64_t)(J.bytes / el));
        swprintf(s, 128, L"%llu %ls  %ls  %ls/S", (unsigned long long)J.files, T(S_PW_FILES), sz, sp);
    } else swprintf(s, 128, L"%llu %ls  %ls", (unsigned long long)J.files, T(S_PW_FILES), sz);
    g_text(bx, PW_H - 24, s, 1, C_ORD);
    if (st == PS_RUN) small_button(PW_W - 14, PW_H - 32, T(S_PW_CANCEL), ID_PW_CANCEL, C_ORD, 0);
    countdown(fg);
}
