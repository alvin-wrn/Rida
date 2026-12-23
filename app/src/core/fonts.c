#include "core/fonts.h"

#include "core/i18n.h"
#include "core/jobs.h"
#include "core/paths.h"
#include "core/settings.h"
#include "kit/font.h"
#include "kit/io.h"
#include "ui/ui.h"
#include "views/reader_state.h"

#include <stdlib.h>

typedef struct List { FontFamily *v; int n, cap; } List;

static List fonts;
static int state; /* 0 = not asked, 1 = looking, 2 = known */

static void add(void *user, const char *family, int added) {
    List *l = user;
    FontFamily f = {k_strdup(family), added};
    K_PUSH(l->v, l->n, l->cap, f);
}

static int order(const void *a, const void *b) {
    const FontFamily *x = a, *y = b;
    if (x->added != y->added) return y->added - x->added;
    return k_stricmp(x->name, y->name);
}

static void work(void *arg) {
    List *l = arg;
    wchar_t *dir = path_join(path_data_dir(), L"fonts");
    k_sysfont_add_folder(dir);
    k_free(dir);
    k_sysfont_families(add, l);
    if (l->n) qsort(l->v, (size_t)l->n, sizeof(FontFamily), order);
}

static void done(void *arg) {
    List *l = arg;
    for (int i = 0; i < fonts.n; i++) k_free(fonts.v[i].name);
    k_free(fonts.v);
    fonts = *l;
    k_free(l);
    state = 2;
    ui_redraw();
}

static void look(void) {
    state = 1;
    job_run(JOB_SOON, work, done, k_alloc(sizeof(List)));
}

int fonts_list(const FontFamily **v) {
    if (!state) look();
    *v = fonts.v;
    return fonts.n;
}

/* ---- installing ---- */

static FontUse wanted;

void font_install_for(FontUse use) { wanted = use; }

void fonts_start(void) {
    const char *name = setting("ui.font", "");
    if (!*name) return;
    wchar_t *dir = path_join(path_data_dir(), L"fonts");
    k_sysfont_add_folder(dir);
    k_free(dir);
    ui_font(name); /* if it is gone, the usual one */
}

typedef struct Install { FontUse use; wchar_t *file; int ok; char family[80]; } Install;

static void install_work(void *arg) {
    Install *i = arg;
    size_t n;
    u8 *d = k_file_load(i->file, &n);
    /* what it says it is, not what its name says */
    int font = d && n > 12 && (!memcmp(d, "\0\1\0\0", 4) || !memcmp(d, "OTTO", 4) || !memcmp(d, "true", 4));
    KFont *f = font ? k_font_open(d, n, 0, 1) : NULL;
    if (f && k_font_family_name(d, n, i->family, sizeof(i->family))) {
        wchar_t *dir = path_join(path_data_dir(), L"fonts"), *to = path_join(dir, path_file_name(i->file));
        path_make_dirs(dir);
        i->ok = k_file_save(to, d, n);
        k_free(to);
        k_free(dir);
    }
    k_font_free(f);
    k_free(d);
}

static void install_done(void *arg) {
    Install *i = arg;
    char s[200];
    if (i->ok) {
        look();
        if (i->use == FONT_FOR_UI) {
            wchar_t *dir = path_join(path_data_dir(), L"fonts");
            k_sysfont_add_folder(dir);
            k_free(dir);
            int good = ui_font(i->family);
            setting_set("ui.font", good ? i->family : NULL);
            ui_toast(good ? tr_fill(s, sizeof(s), T(UI_FONT_READY), i->family, NULL) : T(UI_FONT_BAD));
            goto end;
        }
        k_strlcpy(style.font, i->family, sizeof(style.font));
        reader_style_changed(1);
        ui_toast(tr_fill(s, sizeof(s), T(FONT_INSTALLED), i->family, NULL));
    } else {
        ui_toast(T(FONT_BAD));
    }
end:
    k_free(i->file);
    k_free(i);
}

void font_install(const wchar_t *file) {
    Install *i = k_alloc(sizeof(*i));
    i->file = path_dup(file);
    i->use = wanted;
    wanted = FONT_FOR_BOOKS;
    job_run(JOB_NOW, install_work, install_done, i);
}
