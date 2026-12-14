#pragma once
#include <stdint.h>
#include <wchar.h>

#define APP_NAME    L"PIXPACK"
#define APP_VERSION L"1.0.0"
#define PROGID      L"PixPack.Archive"

#define WIN_W 600
#define WIN_H 520
#define PW_W  440
#define PW_H  132

#define NEXT 22
#define MAXEXT 31
extern const wchar_t *EXTS[NEXT];
typedef struct { wchar_t e[16]; int on, custom, ok; } Ext;
extern Ext X[MAXEXT];
extern int NX;
enum { POL_NONE, POL_OURS, POL_STALE, POL_FOREIGN };

enum { ST_INFO, ST_OK, ST_WARN, ST_ERR };
enum { MODE_SMART, MODE_FOLDER, MODE_HERE };
enum { JOB_EXTRACT, JOB_ZIP };
enum { PS_RUN, PS_PASS, PS_DONE, PS_ERR };
enum { FMT_ZIP, FMT_7Z };

typedef struct {
    int lang, sound, mode, select, recycle, zipMenu, firstDone;
    int nOk, nOn, pol, polBusy;
    int packOpen, packFmt, packBusy, packDirCustom, packLevel;
    wchar_t packName[96], packAuto[96], packDir[1040];
    int64_t packTotal; int packPending;
    wchar_t status[256]; int statusKind; double statusT;
} App;
extern App A;

#define MAXPK 1000
typedef struct { wchar_t path[1040]; int dir, id; int64_t size; } PItem;
extern PItem *PK;
extern int NPK;

typedef struct {
    int kind, state;
    wchar_t title[260], cur[260], msg[300], result[1040];
    volatile double frac; volatile uint64_t bytes, files;
    volatile int cancel;
    wchar_t pass[128]; int passLen, passWrong;
    double t0, tEnd, closeAt, closeLen;
    int hover;
} Job;
extern Job J;

void log_add(const wchar_t *tag, const wchar_t *fmt, ...);
int  log_count(void);
const wchar_t *log_line(int i);

void plat_minimize(void);
void plat_close(void);
void plat_save_settings(void);
void plat_beep(int kind);
void plat_make_default(void);
void plat_unregister(void);
void plat_refresh_assoc(void);
void plat_set_zipmenu(int on);
void plat_pass_submit(int ok);
void plat_job_close(void);
void plat_ext_changed(void);
void plat_open_settings(void);
void plat_pack_lock(int on);
void plat_pack_remove(int i);
void plat_pack_clear(void);
void plat_pack_pick_files(void);
void plat_pack_pick_dir(void);
void plat_pack_build(void);
void plat_pack_cancel(void);
void plat_pack_refresh(void);
int  plat_clip_text(wchar_t *out, int max);
int  plat_pack_estimate(int64_t *bytes);

void ui_init(void);
void ui_frame(double t, double dt);
int  ui_hit(int x, int y);
void ui_mouse_move(int x, int y);
void ui_mouse_down(int x, int y);
void ui_mouse_up(int x, int y);
void ui_key(int vk);
void ui_char(int ch);
void ui_wheel(int d);
void ui_set_status(int kind, const wchar_t *fmt, ...);

void pw_frame(double t, double dt);
int  pw_hit(int x, int y);
void pw_mouse_move(int x, int y);
void pw_mouse_up(int x, int y);

int  assoc_register(const wchar_t *exe);
void assoc_unregister(void);
int  assoc_check(const wchar_t *exe);
int  assoc_policy_state(const wchar_t *exe);
int  assoc_policy_run(void *parent, const wchar_t *exe, int remove);
int  assoc_admin(int argc, wchar_t **argv, const wchar_t *exe);
int  ext_valid(const wchar_t *e);
void ext_load(const wchar_t *offList, const wchar_t *customList);
void ext_lists(wchar_t *offList, wchar_t *customList, int n);
int  ext_add(const wchar_t *e);
void ext_toggle(int i);
void assoc_open_settings(void);
int  assoc_zipmenu(const wchar_t *exe, int on);

int  ex_extract(const wchar_t *archive, int mode, wchar_t *selOut, int selMax, int *nSel);
int  ex_zip(wchar_t **paths, int n, wchar_t *outPath, int outMax);
int  ex_pack(wchar_t **paths, int n, const wchar_t *dir, const wchar_t *name, int fmt, int level, wchar_t *outPath, int outMax);
void ex_auto_name(wchar_t **paths, int n, wchar_t *out, int max);
int  ex_is_archive(const wchar_t *path);
extern const char *(*ex_pass_cb)(void);

enum {
    S_TITLE_SUB, S_ASSOC, S_ASSOC_ALL, S_ASSOC_SOME, S_MAKE_DEFAULT, S_DEFAULT_OK, S_UNREG,
    S_MODE, S_MODE_SMART, S_MODE_FOLDER, S_MODE_HERE, S_MODE_HINT0, S_MODE_HINT1, S_MODE_HINT2,
    S_OPT_SELECT, S_OPT_RECYCLE, S_OPT_ZIPMENU, S_OPT_SOUND, S_OPT_LANG, S_DROP,
    S_ST_READY, S_ST_SETTINGS, S_ST_UNREG, S_ST_FIRST,
    S_PW_EXTRACT, S_PW_ZIP, S_PW_DONE, S_PW_DONE_ZIP, S_PW_PASS, S_PW_PASS_WRONG, S_PW_OK, S_PW_CANCEL, S_PW_CLOSE, S_PW_FILES,
    S_ERR_OPEN, S_ERR_PASS, S_ERR_ENC, S_ERR_DISK, S_ERR_CORRUPT, S_ERR_CANCEL, S_ERR_WRITE, S_ERR_EMPTY,
    S_MENU_ZIP, S_APPLY, S_PENDING, S_TYPES_HINT, S_WIN_SETTINGS, S_ST_UAC, S_ST_POL_OK, S_ST_POL_FAIL, S_ST_POL_FOREIGN,
    S_ST_ADDED, S_ST_BADEXT, S_ST_FULL,
    S_PACK_BTN, S_BACK, S_PACK_DROP, S_PACK_DROP2, S_PACK_ADD, S_PACK_CLEAR, S_PACK_NAME, S_PACK_WHERE, S_PACK_CHANGE,
    S_PACK_GO, S_PACK_ITEMS, S_PACK_RUN, S_ST_PACKED, S_ST_PACK_EMPTY, S_ST_PACK_LIMIT, S_PACK_AUTOHINT, S_PACK_LEVEL, S_PACK_STORE, S_PACK_NORMAL, S_PACK_MAX, S_COUNT
};
const wchar_t *T(int id);
#define L3(ru, en, zh) (A.lang == 2 ? (zh) : A.lang == 1 ? (en) : (ru))
