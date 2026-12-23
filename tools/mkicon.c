/*
 * Draws assets/logo.svg into app/res/logo.ico (all sizes, 32-bit with alpha).
 * Only needed if the logo changes: the result is kept in the repository.
 */
#include "kit/draw.h"
#include "kit/io.h"

#include <stdio.h>

static void le(KBuf *b, u32 v, int bytes) {
    while (bytes--) k_buf_byte(b, (u8)v), v >>= 8;
}

int main(void) {
    static const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 128, 256};
    size_t n;
    char *svg = (char *)k_file_load(L"assets/logo.svg", &n);
    KPath p = {0};
    if (!svg) {
        puts("assets/logo.svg not found");
        return 1;
    }
    KXml x;
    k_xml_init(&x, svg, n);
    for (KXmlEvent e; (e = k_xml_next(&x)) != K_XML_EOF;)
        if (e == K_XML_OPEN && !strcmp(x.name, "path") && k_xml_attr(&x, "d")) k_path_svg(&p, k_xml_attr(&x, "d"));
    float b[4];
    k_path_bounds(&p, b);
    KBuf head = {0}, body = {0};
    le(&head, 0, 2), le(&head, 1, 2), le(&head, K_COUNT(sizes), 2);
    for (int i = 0; i < K_COUNT(sizes); i++) {
        int s = sizes[i];
        u32 *px = k_alloc((size_t)(s * s) * 4);
        KCanvas c;
        k_canvas_init(&c, px, s, 0, 0, s, s);
        float k = (float)s * 0.94f / K_MAX(b[2] - b[0], b[3] - b[1]);
        KMat m = k_mat(k, 0, 0, k, ((float)s - (b[0] + b[2]) * k) / 2, ((float)s - (b[1] + b[3]) * k) / 2);
        KPaint paint = k_solid(0xFFC37B52);
        k_canvas_fill_path(&c, &p, m, 0, &paint);
        size_t mask = (size_t)((s + 31) / 32 * 4 * s), size = 40 + (size_t)(s * s) * 4 + mask;
        le(&head, (u32)(s & 255), 1), le(&head, (u32)(s & 255), 1), le(&head, 0, 2), le(&head, 1, 2), le(&head, 32, 2);
        le(&head, (u32)size, 4), le(&head, (u32)(6 + 16 * K_COUNT(sizes) + body.len), 4);
        le(&body, 40, 4), le(&body, (u32)s, 4), le(&body, (u32)s * 2, 4), le(&body, 1, 2), le(&body, 32, 2);
        for (int z = 0; z < 6; z++) le(&body, 0, 4);
        for (int y = s - 1; y >= 0; y--)
            for (int q = 0; q < s; q++) {
                u32 v = px[y * s + q], a = v >> 24; /* icons are not premultiplied */
                u32 o = a << 24;
                for (int ch = 0; ch < 24 && a; ch += 8) o |= K_MIN((v >> ch & 255) * 255 / a, 255u) << ch;
                le(&body, o, 4);
            }
        for (size_t z = 0; z < mask; z++) k_buf_byte(&body, 0);
        k_free(px);
    }
    k_buf_append(&head, body.data, body.len);
    printf("%u bytes\n", (unsigned)head.len);
    return !k_file_save(L"app/res/logo.ico", head.data, head.len);
}
