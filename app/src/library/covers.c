#include "library/covers.h"

#include "addons/formats.h"
#include "core/jobs.h"
#include "core/paths.h"
#include "ui/ui.h"

#define SLOTS 160

typedef struct Cover {
    u64 key;
    GfxTexture *tex;
    enum { EMPTY, PENDING, READY, FAILED } state;
    double used;
    int asked; /* width it was asked at */
    u32 generation;
} Cover;

typedef struct Job {
    u64 key;
    wchar_t *path;
    char ext[16];
    int w, h, ok;
    volatile long cancel;
    u32 *px;
} Job;

static Cover covers[SLOTS];
static int running;

/* A picture a little narrower than the page leaves a strip of paper at each side.
 * Returns how wide it is, 0 if the page is anything else. */
static int strip(const Job *j) {
    int n = 0;
    for (; n < j->w / 10; n++)
        for (int y = 0; y < j->h; y++)
            if ((j->px[y * j->w + n] & j->px[y * j->w + j->w - 1 - n]) != 0xFFFFFFFF) goto end;
end:
    if (!n || n == j->w / 10) return 0;
    /* text has paper all around; a picture reaches its edges from top to bottom */
    int drawn = 0;
    for (int y = 0; y < j->h; y++) drawn += j->px[y * j->w + n + 1] != 0xFFFFFFFF && j->px[y * j->w + j->w - 2 - n] != 0xFFFFFFFF;
    return drawn * 10 > j->h * 9 ? n + 2 : 0;
}

static void work(void *arg) {
    Job *j = arg;
    const RidaFormat *f = format_for(j->ext);
    RidaLayout l;
    memset(&l, 0, sizeof(l));
    l.struct_size = sizeof(l);
    l.width = 640, l.height = 960, l.font_scale = 1;
    l.fg = 0xFF241F1B, l.bg = 0xFFFFFFFF, l.link = 0xFFA2572E;
    RidaDoc *d = NULL;
    RidaPageInfo pi = {0, 0, 0};
    if (!f || f->open(format_host(), j->path, NULL, &l, &d) != RIDA_OK) return;
    if (f->page_count(d) > 0) {
        if (f->prepare_page) f->prepare_page(d, 0);
        if (f->page_info(d, 0, &pi) == RIDA_OK && pi.width > 0 && pi.height > 0) {
            float scale = (float)j->w / pi.width;
            /* long pages show their top; landscape ones keep their shape */
            if (pi.height * scale < (float)j->h) j->h = K_MAX((int)(pi.height * scale), 8);
            j->px = k_alloc((size_t)j->w * (size_t)j->h * 4);
            for (int i = 0; i < j->w * j->h; i++) j->px[i] = 0xFFFFFFFF;
            RidaTile t = {scale, 0, 0, j->w, j->h, j->px, j->w, &j->cancel};
            j->ok = f->render(d, 0, &t) == RIDA_OK;
            int side = j->ok ? strip(j) : 0;
            if (side) { /* larger, so that the picture fills all of it */
                t.scale = scale * (float)j->w / (float)(j->w - 2 * side);
                t.x = (int)((pi.width * t.scale - (float)j->w) / 2);
                t.y = K_MAX((int)((K_MIN(pi.height * scale, (float)j->h) * t.scale / scale - (float)j->h) / 2), 0);
                for (int i = 0; i < j->w * j->h; i++) j->px[i] = 0xFFFFFFFF;
                j->ok = f->render(d, 0, &t) == RIDA_OK;
            }
        }
    }
    f->close(d);
}

static void ask(Cover *c, const LibItem *it, int w, int h);

static void done(void *arg) {
    Job *j = arg;
    running--;
    for (int i = 0; i < SLOTS; i++) {
        Cover *c = &covers[i];
        if (c->state == EMPTY || c->key != j->key) continue;
        GfxTexture *t = j->ok ? gfx_texture_new(j->w, j->h, 0, 1, j->px, j->w * 4) : NULL;
        if (t && c->tex && c->generation == gfx_generation()) gfx_texture_free(c->tex);
        if (t) c->tex = t;
        c->state = c->tex ? READY : FAILED;
        c->generation = gfx_generation();
    }
    k_free(j->px);
    k_free(j->path);
    k_free(j);
}

GfxTexture *cover_get(const LibItem *it, int w, int h, int *failed) {
    Cover *oldest = NULL;
    *failed = it->cloud;
    if (it->cloud) return NULL;
    for (int i = 0; i < SLOTS; i++) {
        Cover *c = &covers[i];
        if (c->state != EMPTY && c->key == it->key) {
            c->used = ui.time;
            *failed = c->state == FAILED;
            if (c->state == READY && c->generation != gfx_generation()) {
                c->tex = NULL; /* died with the old device */
                c->state = EMPTY;
                break;
            }
            /* shown larger than it was drawn: this one does until the good one comes */
            if (c->state == READY && c->asked * 115 < w * 100 && running < jobs_workers() / 2 + 1) ask(c, it, w, h);
            return c->tex;
        }
        if (c->state != PENDING && (!oldest || c->state == EMPTY || (oldest->state != EMPTY && c->used < oldest->used))) oldest = c;
    }
    /* a few at a time, so that scrolling on asks for what is visible now */
    if (!oldest || running >= jobs_workers() / 2 + 1) return NULL;
    if (oldest->tex) gfx_texture_free(oldest->tex);
    oldest->tex = NULL;
    oldest->key = it->key;
    oldest->state = PENDING;
    oldest->used = ui.time;
    ask(oldest, it, w, h);
    return NULL;
}

static void ask(Cover *c, const LibItem *it, int w, int h) {
    c->asked = w;
    Job *j = k_alloc(sizeof(*j));
    j->key = it->key;
    j->path = path_dup(it->path);
    memcpy(j->ext, it->ext, sizeof(j->ext));
    j->w = w;
    j->h = h;
    running++;
    job_run(JOB_LATER, work, done, j);
}
