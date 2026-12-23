/*
 * Builds the catalog that the app downloads, from the folders in plugins/.
 *
 *     mkindex                 writes plugins/index.json; DLLs are downloaded
 *                             from the "plugins" release of the repository
 *     mkindex local FOLDER    writes a complete catalog to FOLDER, with the DLLs
 *                             of build/release, for Rida.exe --catalog FOLDER
 *
 * An add-on is a folder with a plugin.json inside plugins/<kind>s. Nothing has
 * to be registered anywhere: being there is enough.
 *
 * A published DLL never changes: when the version of a plugin is the one already
 * in the index, its hash is kept. To publish a change, raise the version.
 */
#include "kit/io.h"

#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define RELEASE "https://github.com/alvin-wrn/Rida/releases/download/plugins"

static const char *const kinds[][2] = {
    {"formats", "format"}, {"themes", "theme"}, {"languages", "language"}, {"extensions", "extension"}};

static const char *local; /* folder, or NULL */
static KArena old_arena;
static const KJson *old_index;
static int errors;

static u8 *load(const char *path, size_t *n) {
    wchar_t *w = k_utf8_to_wide(path);
    u8 *d = k_file_load(w, n);
    k_free(w);
    return d;
}

static int save(const char *path, const void *d, size_t n) {
    char dir[600];
    snprintf(dir, sizeof(dir), "%s", path);
    for (char *s = dir + 1; *s; s++) {
        if (*s != '/' && *s != '\\') continue;
        char c = *s;
        *s = 0;
        wchar_t *w = k_utf8_to_wide(dir);
        CreateDirectoryW(w, NULL);
        k_free(w);
        *s = c;
    }
    wchar_t *w = k_utf8_to_wide(path);
    int ok = k_file_save(w, d, n);
    k_free(w);
    return ok;
}

static void fail(const char *where, const char *what) {
    printf("%s: %s\n", where, what);
    errors++;
}

static const char *published_hash(const char *id, const char *version, const char *file, double *size) {
    const KJson *l = k_json_get(old_index, "plugins");
    for (const KJson *p = l ? l->child : NULL; p; p = p->next) {
        if (strcmp(k_json_str(p, "id", ""), id) || strcmp(k_json_str(p, "version", ""), version)) continue;
        const KJson *f = k_json_get(p, "files");
        for (f = f ? f->child : NULL; f; f = f->next)
            if (!strcmp(k_json_str(f, "path", ""), file)) {
                *size = k_json_num(f, "size", 0);
                return k_json_str(f, "sha256", NULL);
            }
    }
    return NULL;
}

static void add_file(KBuf *out, const char *kind, const KJson *m, const char *file, int first) {
    const char *id = k_json_str(m, "id", ""), *version = k_json_str(m, "version", "");
    char src[600], url[700], hex[65], line[1200];
    int dll = k_ends_with_i(file, ".dll");
    double size = 0;
    if (dll) snprintf(src, sizeof(src), "build/release/plugins/%s/%s", id, file);
    else snprintf(src, sizeof(src), "plugins/%s/%s/%s", kind, id, file);
    if (dll && !local) snprintf(url, sizeof(url), RELEASE "/%s-%s.dll", id, version);
    else snprintf(url, sizeof(url), "%s/%s/%s", kind, id, file);

    const char *known = dll && !local ? published_hash(id, version, file, &size) : NULL;
    if (known) {
        snprintf(hex, sizeof(hex), "%s", known);
    } else {
        size_t n;
        u8 *d = load(src, &n);
        if (!d) {
            fail(src, "cannot be read");
            return;
        }
        /* git would change these and the hash would no longer match */
        if (!dll && memchr(d, '\r', n)) fail(src, "must have LF line endings");
        k_sha256_hex(d, n, hex);
        size = (double)n;
        if (local) {
            snprintf(line, sizeof(line), "%s/%s", local, url);
            if (!save(line, d, n)) fail(line, "cannot be written");
        } else if (dll) {
            printf("new: %s-%s.dll\n", id, version); /* the publishing script uploads these */
        }
        k_free(d);
    }
    snprintf(line, sizeof(line), "%s\n    {\"path\": \"%s\", \"url\": \"%s\", \"sha256\": \"%s\", \"size\": %.0f}", first ? "" : ",", file, url, hex, size);
    k_buf_str(out, line);
}

static int built(const char *id, const char *file) {
    char path[600];
    snprintf(path, sizeof(path), "build/release/plugins/%s/%s", id, file);
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

static int add(KBuf *out, const char *kind, const char *type, const char *id, int first) {
    char path[600], s[700];
    size_t n;
    snprintf(path, sizeof(path), "plugins/%s/%s/plugin.json", kind, id);
    char *text = (char *)load(path, &n);
    if (!text) return 0; /* not an add-on */
    KArena a = {0};
    const KJson *m = k_json_parse(&a, text, n);
    const char *entry = k_json_str(m, "entry", "");
    if (!m) fail(path, "is not valid JSON");
    else if (strcmp(k_json_str(m, "id", ""), id)) fail(path, "\"id\" must be the name of the folder");
    else if (strcmp(k_json_str(m, "type", ""), type)) fail(path, "\"type\" does not match the folder it is in");
    else if (!*k_json_str(m, "version", "") || !*entry) fail(path, "\"version\" and \"entry\" are required");
    else if (local && k_ends_with_i(entry, ".dll") && !built(id, entry)) printf("%s: not built, left out\n", id);
    else {
        while (n && text[n - 1] != '}') n--;
        n--;
        while (n && (text[n - 1] == '\n' || text[n - 1] == ' ')) n--;
        k_buf_str(out, first ? "\n" : ",\n");
        k_buf_append(out, text, n);
        snprintf(path, sizeof(path), "plugins/%s/%s/README.md", kind, id);
        size_t rn;
        u8 *readme = load(path, &rn);
        if (readme) {
            snprintf(s, sizeof(s), ",\n  \"readme\": \"%s/%s/README.md\"", kind, id);
            k_buf_str(out, s);
            snprintf(s, sizeof(s), "%s/%s/%s/README.md", local ? local : "", kind, id);
            if (local) save(s, readme, rn);
        }
        k_free(readme);
        k_buf_str(out, ",\n  \"files\": [");
        add_file(out, kind, m, "plugin.json", 1);
        add_file(out, kind, m, entry, 0);
        const KJson *x = k_json_get(m, "assets");
        for (x = x ? x->child : NULL; x; x = x->next)
            if (x->type == K_JSON_STRING) add_file(out, kind, m, x->str, 0);
        k_buf_str(out, "\n  ]\n}");
        printf("%-10s %-12s %s\n", type, id, k_json_str(m, "version", ""));
        k_arena_free(&a);
        k_free(text);
        return 1;
    }
    k_arena_free(&a);
    k_free(text);
    return 0;
}

int main(int argc, char **argv) {
    KBuf out = {0};
    int count = 0;
    char path[600];
    if (argc == 3 && !strcmp(argv[1], "local")) local = argv[2];
    else if (argc != 1) {
        puts("mkindex [local FOLDER]");
        return 2;
    }
    size_t n;
    char *old = (char *)load("plugins/index.json", &n);
    if (old) old_index = k_json_parse(&old_arena, old, n);
    k_buf_str(&out, "{\"schema\": 1, \"plugins\": [");
    for (int k = 0; k < K_COUNT(kinds); k++) {
        WIN32_FIND_DATAA d;
        snprintf(path, sizeof(path), "plugins/%s/*", kinds[k][0]);
        HANDLE h = FindFirstFileA(path, &d);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (d.cFileName[0] == '.' || !(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            count += add(&out, kinds[k][0], kinds[k][1], d.cFileName, !count);
        } while (FindNextFileA(h, &d));
        FindClose(h);
    }
    k_buf_str(&out, "\n]}\n");
    if (errors) {
        printf("%d errors, nothing was written\n", errors);
        return 1;
    }
    snprintf(path, sizeof(path), "%s/index.json", local ? local : "plugins");
    if (!save(path, out.data, out.len)) {
        printf("cannot write %s\n", path);
        return 1;
    }
    printf("%d add-ons in %s\n", count, path);
    return 0;
}
