/* Installed fonts, found through the registry and opened on first use. */
#include "kit/font.h"
#include "kit/io.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct Face {
    char *family;
    wchar_t *path;
    int index, weight, italic;
    KFont *font;
    int tried, added;
} Face;

static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
static SRWLOCK lock = SRWLOCK_INIT;
static Face *faces;
static int nfaces, cfaces;

static const struct { const char *word; int weight; } weights[] = {
    {"Thin", 100}, {"ExtraLight", 200}, {"Light", 300}, {"Semilight", 350}, {"SemiLight", 350}, {"DemiLight", 350},
    {"Regular", 400}, {"Medium", 500}, {"Semibold", 600}, {"SemiBold", 600}, {"DemiBold", 600}, {"Demibold", 600},
    {"Demi", 600}, {"Bold", 700}, {"ExtraBold", 800}, {"Black", 900}, {"Heavy", 900}};

/* "Segoe UI Semibold Italic" -> "Segoe UI", 600, italic */
static void split_name(char *name, int *weight, int *italic) {
    *weight = 400;
    *italic = 0;
    for (int changed = 1; changed;) {
        changed = 0;
        size_t n = strlen(name);
        while (n && name[n - 1] == ' ') name[--n] = 0;
        char *sp = strrchr(name, ' ');
        if (!sp) break;
        if (!strcmp(sp + 1, "Italic") || !strcmp(sp + 1, "Oblique")) {
            *italic = 1;
            *sp = 0;
            changed = 1;
            continue;
        }
        for (int i = 0; i < K_COUNT(weights) && !changed; i++) {
            if (strcmp(sp + 1, weights[i].word)) continue;
            *weight = weights[i].weight;
            *sp = 0;
            changed = 1;
        }
    }
}

static void add_face(char *name, const wchar_t *path, int index) {
    Face f;
    memset(&f, 0, sizeof(f));
    f.index = index;
    split_name(name, &f.weight, &f.italic);
    f.family = k_strdup(name);
    size_t bytes = (wcslen(path) + 1) * sizeof(wchar_t);
    f.path = k_alloc(bytes);
    memcpy(f.path, path, bytes);
    K_PUSH(faces, nfaces, cfaces, f);
}

static void scan(HKEY root) {
    HKEY key;
    if (RegOpenKeyExW(root, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", 0, KEY_READ, &key)) return;
    wchar_t dir[MAX_PATH], name[256], file[512], full[1024];
    UINT dl = GetWindowsDirectoryW(dir, MAX_PATH);
    for (DWORD i = 0;; i++) {
        DWORD nn = 256, nf = sizeof(file) - sizeof(wchar_t), type;
        LONG r = RegEnumValueW(key, i, name, &nn, NULL, &type, (BYTE *)file, &nf);
        if (r == ERROR_NO_MORE_ITEMS) break;
        if (r || type != REG_SZ) continue;
        file[nf / sizeof(wchar_t)] = 0;
        full[0] = 0;
        if (!wcschr(file, L'\\') && dl < MAX_PATH) {
            wcscpy(full, dir);
            wcscat(full, L"\\Fonts\\");
        }
        wcscat(full, file);
        char *u = k_wide_to_utf8(name), *par = strrchr(u, '('), *path8 = k_wide_to_utf8(full);
        if (par) *par = 0;
        if (k_ends_with_i(path8, ".ttf") || k_ends_with_i(path8, ".ttc") || k_ends_with_i(path8, ".otf")) {
            /* collections list their faces as "A & B & C" */
            int index = 0;
            for (char *s = u; s; index++) {
                char *amp = strstr(s, " & ");
                if (amp) *amp = 0;
                add_face(s, full, index);
                s = amp ? amp + 3 : NULL;
            }
        }
        k_free(path8);
        k_free(u);
    }
    RegCloseKey(key);
}

static BOOL CALLBACK init(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o, (void)p, (void)c;
    scan(HKEY_LOCAL_MACHINE);
    scan(HKEY_CURRENT_USER);
    return TRUE;
}

/* i instead of a pointer: the list may move when fonts are added. */
static KFont *open_face(int i) {
    AcquireSRWLockExclusive(&lock);
    Face *f = &faces[i];
    if (!f->tried) {
        size_t n;
        const u8 *d = k_file_map(f->path, &n);
        f->tried = 1;
        if (d) f->font = k_font_open(d, n, f->index, 1);
    }
    KFont *r = f->font;
    ReleaseSRWLockExclusive(&lock);
    return r;
}

/* Family (preferring the typographic one) and style from the name table. */
static int font_name(const u8 *d, size_t n, char *out, size_t size) {
    char part[4][128] = {"", "", "", ""}; /* ids 1, 2, 16, 17 */
    if (n < 12) return 0;
    int tables = k_be16(d + 4);
    const u8 *t = NULL;
    for (int i = 0; i < tables && 28 + (size_t)i * 16 <= n; i++)
        if (!memcmp(d + 12 + i * 16, "name", 4)) {
            u32 off = k_be32(d + 12 + i * 16 + 8);
            if (off < n && n - off >= 6) t = d + off;
        }
    if (!t) return 0;
    const u8 *end = d + n, *str = t + k_be16(t + 4);
    for (int i = 0; i < k_be16(t + 2) && t + 6 + (i + 1) * 12 <= end; i++) {
        const u8 *r = t + 6 + i * 12;
        int id = k_be16(r + 6), len = k_be16(r + 8), slot = id == 1 ? 0 : id == 2 ? 1 : id == 16 ? 2 : id == 17 ? 3 : -1;
        const u8 *s = str + k_be16(r + 10);
        if (slot < 0 || k_be16(r) != 3 || s + len > end || s < d) continue;
        if (part[slot][0] && k_be16(r + 4) != 0x409) continue; /* English wins */
        size_t k = 0;
        for (int c = 0; c + 1 < len && k + 4 < sizeof(part[0]); c += 2) k += (size_t)k_utf8_put(part[slot] + k, (u32)k_be16(s + c));
        part[slot][k] = 0;
    }
    int a = part[2][0] ? 2 : 0;
    if (!part[a][0]) return 0;
    k_strlcpy(out, part[a], size);
    if (part[a + 1][0]) {
        size_t k = strlen(out);
        if (k + 1 < size) out[k++] = ' ', k_strlcpy(out + k, part[a + 1], size - k);
    }
    return 1;
}

/* The name k_sysfont knows it by, so without the style. */
int k_font_family_name(const u8 *data, size_t n, char *out, int size) {
    int weight, italic;
    if (!font_name(data, n, out, (size_t)size)) return 0;
    split_name(out, &weight, &italic);
    return 1;
}

void k_sysfont_add_folder(const wchar_t *dir) {
    WIN32_FIND_DATAW d;
    wchar_t path[1024];
    size_t dl = dir ? wcslen(dir) : 0;
    if (!dl || dl > 700) return;
    InitOnceExecuteOnce(&once, init, NULL, NULL);
    wcscpy(path, dir);
    wcscpy(path + dl, L"\\*");
    HANDLE h = FindFirstFileW(path, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        char *u = k_wide_to_utf8(d.cFileName), name[300];
        int font = k_ends_with_i(u, ".ttf") || k_ends_with_i(u, ".otf"), known = 0;
        k_free(u);
        if (!font || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        path[dl] = L'\\';
        wcscpy(path + dl + 1, d.cFileName);
        AcquireSRWLockExclusive(&lock);
        for (int i = 0; i < nfaces && !known; i++) known = !_wcsicmp(faces[i].path, path);
        ReleaseSRWLockExclusive(&lock);
        size_t n;
        const u8 *data = known ? NULL : k_file_map(path, &n);
        if (!data || !font_name(data, n, name, sizeof(name))) continue;
        AcquireSRWLockExclusive(&lock);
        add_face(name, path, 0);
        faces[nfaces - 1].added = 1;
        ReleaseSRWLockExclusive(&lock);
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

void k_sysfont_families(void (*fn)(void *, const char *, int), void *user) {
    InitOnceExecuteOnce(&once, init, NULL, NULL);
    AcquireSRWLockShared(&lock);
    for (int i = 0; i < nfaces; i++) {
        int seen = 0;
        for (int k = 0; k < i && !seen; k++) seen = !k_stricmp(faces[k].family, faces[i].family);
        if (!seen) fn(user, faces[i].family, faces[i].added);
    }
    ReleaseSRWLockShared(&lock);
}

KFont *k_sysfont(const char *family, int weight, int italic) {
    static const struct { const char *generic, *real; } map[] = {
        {"serif", "Georgia"}, {"sans-serif", "Segoe UI"}, {"monospace", "Consolas"}, {"system-ui", "Segoe UI"},
        {"cursive", "Segoe Script"}, {"fantasy", "Segoe UI"}, {"ui-serif", "Georgia"}, {"ui-sans-serif", "Segoe UI"},
        {"ui-monospace", "Consolas"}, {"Helvetica", "Arial"}, {"Times", "Times New Roman"}, {"Courier", "Courier New"}};
    InitOnceExecuteOnce(&once, init, NULL, NULL);
    for (int i = 0; i < K_COUNT(map); i++)
        if (!k_stricmp(map[i].generic, family)) family = map[i].real;
    int score = 1 << 30, best = -1;
    AcquireSRWLockShared(&lock);
    for (int i = 0; i < nfaces; i++) {
        Face *f = &faces[i];
        if (k_stricmp(f->family, family)) continue;
        int d = f->weight > weight ? f->weight - weight : weight - f->weight;
        /* on a tie bold prefers heavier and regular prefers lighter */
        int s = d * 2 + ((weight >= 500) != (f->weight >= weight)) + (f->italic != !!italic) * 4000;
        if (s < score) {
            score = s;
            best = i;
        }
    }
    ReleaseSRWLockShared(&lock);
    return best >= 0 ? open_face(best) : NULL;
}

KFont *k_sysfont_for_char(u32 cp, int weight, int italic) {
    static const char *const order[] = {
        "Segoe UI", "Arial", "Times New Roman", "Yu Gothic", "Yu Gothic UI", "Meiryo", "MS Gothic", "Microsoft YaHei",
        "Microsoft JhengHei", "SimSun", "Malgun Gothic", "Segoe UI Symbol", "Segoe UI Emoji", "Cambria Math", "Nirmala UI",
        "Leelawadee UI", "Ebrima", "Gadugi", "Segoe UI Historic", "SimSun-ExtB"};
    for (int i = 0; i < K_COUNT(order); i++) {
        KFont *f = k_sysfont(order[i], weight, italic);
        if (f && k_font_glyph(f, cp)) return f;
    }
    return NULL;
}
