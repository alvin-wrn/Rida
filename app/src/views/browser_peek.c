/* The right side of the file browser: how many documents a folder holds and
 * which, counted while the reader looks, or the first page of a file. */
#include "addons/formats.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/paths.h"
#include "library/covers.h"
#include "library/roots.h"
#include "library/walk.h"
#include "ui/icon.h"
#include "views/browser_state.h"

#include <math.h>
#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define SAMPLES 6
#define KINDS 12

typedef struct Peek {
    wchar_t *path;
    volatile long cancel, nkinds, nsamples, total, finished;
    struct { char ext[16]; volatile long n; } kinds[KINDS];
    LibItem samples[SAMPLES];
    double bytes;
} Peek;

static Peek *peek;
static double asked;

static void make_item(LibItem *it, const wchar_t *dir, const wchar_t *name, const char *ext, u64 size, u64 modified, int cloud) {
    it->path = path_join(dir, name);
    it->name = k_wide_to_utf8(name);
    k_strlcpy(it->ext, ext, sizeof(it->ext));
    it->size = size;
    it->modified = modified;
    it->cloud = cloud;
    it->key = k_hash(it->path, wcslen(it->path) * sizeof(wchar_t), size ^ modified);
}

/* The UI thread reads the counters as they go up. */
static void found(void *user, const FoundFile *f) {
    Peek *p = user;
    int k = 0;
    while (k < p->nkinds && strcmp(p->kinds[k].ext, f->ext)) k++;
    if (k < KINDS) {
        if (k == p->nkinds) {
            k_strlcpy(p->kinds[k].ext, f->ext, sizeof(p->kinds[k].ext));
            InterlockedIncrement(&p->nkinds);
        }
        p->kinds[k].n++;
    }
    if (p->nsamples < SAMPLES) {
        make_item(&p->samples[p->nsamples], f->dir, f->name, f->ext, f->size, f->modified, f->cloud);
        InterlockedIncrement(&p->nsamples);
    }
    p->bytes += (double)f->size;
    InterlockedIncrement(&p->total);
}

static void work(void *arg) {
    Peek *p = arg;
    /* of an excluded folder it says what would come back */
    walk_documents(&p->path, 1, !roots_excluded(p->path), found, p, &p->cancel);
    InterlockedExchange(&p->finished, 1);
}

static void done(void *arg) {
    Peek *p = arg;
    if (p == peek) {
        ui_redraw();
        return;
    }
    for (int i = 0; i < p->nsamples; i++) {
        k_free(p->samples[i].path);
        k_free(p->samples[i].name);
    }
    k_free(p->path);
    k_free(p);
}

void peek_stop(void) {
    Peek *old = peek;
    peek = NULL;
    if (!old) return;
    if (old->finished) done(old);
    else InterlockedExchange(&old->cancel, 1); /* its job frees it */
}

static void show(const wchar_t *path) {
    if (peek && !wcscmp(peek->path, path)) return;
    peek_stop();
    peek = k_alloc(sizeof(*peek));
    peek->path = path_dup(path);
    asked = ui.time;
    job_run(JOB_SOON, work, done, peek);
}

static void cover(const LibItem *it, R r, int tip) {
    int failed;
    GfxTexture *t = cover_get(it, (int)(r.w * ui.scale), (int)(r.h * ui.scale), &failed);
    if (t) {
        float h = K_MIN(r.w * (float)t->h / (float)t->w, r.h);
        ui_image(r_make(r.x, r.y + (r.h - h) / 2, r.w, h), t, 5, 1);
    } else {
        ui_fill(r, theme.raised, 5);
        ui_icon(r, ICON_FILE, K_MIN(26, r.w * 0.5f), theme.muted);
        if (!failed) ui.animating = 1;
    }
    if (tip) {
        ui_click(ui_id("peek.cover", (int)it->key), r, NULL);
        if (ui.hot == ui_id("peek.cover", (int)it->key)) ui.cursor = UI_CURSOR_ARROW, ui_tooltip(r, it->name);
    }
}

void size_text(u64 b, char *out, size_t size) {
    static const char *const units[] = {"KB", "MB", "GB", "TB"};
    double v = (double)b / 1024;
    int u = 0;
    while (v >= 1000 && u < 3) v /= 1024, u++;
    snprintf(out, size, v < 10 && u ? "%.1f %s" : "%.0f %s", v, units[u]);
}

static void draw_file(R r, const Entry *e) {
    static LibItem it;
    char s[128], kind[64], ext[16];
    path_extension(e->path, ext, sizeof(ext));
    if (!it.path || wcscmp(it.path, e->path)) {
        k_free(it.path);
        k_free(it.name);
        wchar_t *dir = path_parent(e->path);
        make_item(&it, dir ? dir : L"", path_file_name(e->path), ext, e->size, e->modified, 0);
        k_free(dir);
    }
    float w = K_MIN(r.w, 220), h = K_MIN(floorf(w * 1.42f), r.h - 90);
    if (format_knows(ext) && h > 80) cover(&it, r_center(r_top(&r, h), floorf(h / 1.42f), h), 0);
    r_top(&r, 14);
    float used = ui_text_wrap(r, e->name, FONT_STRONG, theme.text, 3);
    r_top(&r, used + 4);
    format_label(ext, kind, sizeof(kind));
    size_text(e->size, s, sizeof(s));
    size_t n = strlen(s);
    if (kind[0]) snprintf(s + n, sizeof(s) - n, "  \xC2\xB7  %s", kind);
    ui_text(r_top(&r, 22), s, FONT_SMALL, theme.muted, UI_LEFT);
}

void peek_draw(R r, const wchar_t *path, const Entry *file) {
    char s[200], n[32];
    if (file) {
        draw_file(r, file);
        return;
    }
    show(path);
    int busy = !peek->finished;
    if (busy) ui.animating = 1;
    char *name = k_wide_to_utf8(path_file_name(path)[0] ? path_file_name(path) : path);
    ui_text(r_top(&r, 30), name, FONT_HEADING, theme.text, UI_LEFT);
    k_free(name);
    R line = r_top(&r, 24);
    long total = peek->total;
    number_text((double)total, n, sizeof(n));
    if (total || !busy) {
        ui_text(line, !total ? T(PEEK_NONE) : total == 1 ? T(LIBRARY_COUNT_ONE) : tr_fill(s, sizeof(s), T(LIBRARY_COUNT), n, NULL), FONT_BODY, total ? theme.text : theme.muted, UI_LEFT);
    } else if (ui.time - asked > 0.2) {
        ui_text(line, T(LIBRARY_SCANNING), FONT_BODY, theme.muted, UI_LEFT);
    }
    if (busy && ui.time - asked > 0.2) ui_spinner(r_right(&line, 24), theme.accent);
    if (!total) return;
    size_text((u64)peek->bytes, s, sizeof(s));
    ui_text(r_top(&r, 20), s, FONT_SMALL, theme.muted, UI_LEFT);
    r_top(&r, 10);

    /* how many of each kind */
    float x = r.x, y = r.y;
    for (int i = 0; i < peek->nkinds; i++) {
        char label[64];
        format_label(peek->kinds[i].ext, label, sizeof(label));
        snprintf(s, sizeof(s), "%s  %ld", label[0] ? label : peek->kinds[i].ext, peek->kinds[i].n);
        float w = ui_text_width(s, FONT_SMALL) + 18;
        if (x + w > r.x + r.w && x > r.x) x = r.x, y += 30;
        R chip = r_make(x, y, K_MIN(w, r.w), 24);
        ui_fill(chip, theme.accent_soft, 7);
        ui_text(chip, s, FONT_SMALL, theme.accent, UI_CENTER);
        x += w + 6;
    }
    r_top(&r, y - r.y + 40);

    /* and some of them */
    float gap = 10, w = floorf((r.w - gap * 2) / 3), h = floorf(w * 1.42f);
    for (int i = 0; i < peek->nsamples && r.y + (float)(i / 3 + 1) * (h + gap) < r.y + r.h; i++)
        cover(&peek->samples[i], r_make(r.x + (float)(i % 3) * (w + gap), r.y + (float)(i / 3) * (h + gap), w, h), 1);
}
