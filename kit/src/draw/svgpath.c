/* SVG path data ("M10 10 L20 20 ..."), every command including arcs. */
#include "kit/draw.h"

#include <math.h>

static const char *skip(const char *s) {
    while (*s == ' ' || *s == ',' || *s == '\t' || *s == '\n' || *s == '\r') s++;
    return s;
}

static int numbers(const char **s, float *v, int n, int arc) {
    for (int i = 0; i < n; i++) {
        *s = skip(*s);
        if (arc && (i == 3 || i == 4)) { /* flags may be glued: "0 01 5 5" */
            if (**s != '0' && **s != '1') return 0;
            v[i] = (float)(*(*s)++ - '0');
            continue;
        }
        const char *e;
        v[i] = (float)k_strtod(*s, &e);
        if (e == *s) return 0;
        *s = e;
    }
    return 1;
}

static double angle(double ux, double uy, double vx, double vy) {
    return atan2(ux * vy - uy * vx, ux * vx + uy * vy);
}

static void arc(KPath *p, double x1, double y1, double rx, double ry, double phi, int large, int sweep, double x2, double y2) {
    rx = fabs(rx);
    ry = fabs(ry);
    if (rx < 1e-9 || ry < 1e-9 || (x1 == x2 && y1 == y2)) {
        k_path_line(p, (float)x2, (float)y2);
        return;
    }
    double s = sin(phi), c = cos(phi), dx = (x1 - x2) / 2, dy = (y1 - y2) / 2;
    double ux = c * dx + s * dy, uy = -s * dx + c * dy;
    double l = ux * ux / (rx * rx) + uy * uy / (ry * ry);
    if (l > 1) rx *= sqrt(l), ry *= sqrt(l);
    double den = rx * rx * uy * uy + ry * ry * ux * ux;
    double k = sqrt(K_MAX(0.0, (rx * rx * ry * ry - den) / den)) * (large == sweep ? -1 : 1);
    double cxp = k * rx * uy / ry, cyp = -k * ry * ux / rx;
    double cx = c * cxp - s * cyp + (x1 + x2) / 2, cy = s * cxp + c * cyp + (y1 + y2) / 2;
    double a = angle(1, 0, (ux - cxp) / rx, (uy - cyp) / ry);
    double d = angle((ux - cxp) / rx, (uy - cyp) / ry, (-ux - cxp) / rx, (-uy - cyp) / ry);
    if (!sweep && d > 0) d -= 2 * K_PI;
    if (sweep && d < 0) d += 2 * K_PI;
    int n = (int)ceil(fabs(d) / (K_PI / 2) - 1e-6);
    n = K_MAX(n, 1);
    double step = d / n, t = 4.0 / 3 * tan(step / 4);
    for (int i = 0; i < n; i++, a += step) {
        double c1 = cos(a), s1 = sin(a), c2 = cos(a + step), s2 = sin(a + step);
        double px[3] = {c1 - t * s1, c2 + t * s2, c2}, py[3] = {s1 + t * c1, s2 - t * c2, s2};
        float o[6];
        for (int j = 0; j < 3; j++) {
            o[j * 2] = (float)(c * rx * px[j] - s * ry * py[j] + cx);
            o[j * 2 + 1] = (float)(s * rx * px[j] + c * ry * py[j] + cy);
        }
        k_path_cubic(p, o[0], o[1], o[2], o[3], o[4], o[5]);
    }
}

int k_path_svg(KPath *p, const char *s) {
    float x = 0, y = 0, sx = 0, sy = 0, cx = 0, cy = 0, v[7];
    char cmd = 0, prev = 0;
    for (;;) {
        s = skip(s);
        if (!*s) return 1;
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z')) cmd = *s++;
        else if (!cmd || cmd == 'z' || cmd == 'Z') return 0;
        int rel = cmd >= 'a';
        char c = (char)(cmd & ~32);
        float ox = rel ? x : 0, oy = rel ? y : 0;
        if (c != 'M' && c != 'Z' && !p->nverbs) return 0;
        /* drawing after a close starts a new subpath at the same origin */
        if (prev == 'Z' && c != 'M' && c != 'Z') k_path_move(p, x, y);
        switch (c) {
        case 'M':
            if (!numbers(&s, v, 2, 0)) return 0;
            x = sx = v[0] + ox;
            y = sy = v[1] + oy;
            k_path_move(p, x, y);
            cmd = rel ? 'l' : 'L'; /* further pairs are lines */
            break;
        case 'L':
            if (!numbers(&s, v, 2, 0)) return 0;
            x = v[0] + ox;
            y = v[1] + oy;
            k_path_line(p, x, y);
            break;
        case 'H':
            if (!numbers(&s, v, 1, 0)) return 0;
            x = v[0] + ox;
            k_path_line(p, x, y);
            break;
        case 'V':
            if (!numbers(&s, v, 1, 0)) return 0;
            y = v[0] + oy;
            k_path_line(p, x, y);
            break;
        case 'C':
        case 'S': {
            float x1, y1;
            int k = c == 'C' ? 2 : 0;
            if (!numbers(&s, v, k + 4, 0)) return 0;
            if (k) x1 = v[0] + ox, y1 = v[1] + oy;
            else if (prev == 'C' || prev == 'S') x1 = 2 * x - cx, y1 = 2 * y - cy;
            else x1 = x, y1 = y;
            cx = v[k] + ox;
            cy = v[k + 1] + oy;
            x = v[k + 2] + ox;
            y = v[k + 3] + oy;
            k_path_cubic(p, x1, y1, cx, cy, x, y);
            break;
        }
        case 'Q':
        case 'T': {
            int k = c == 'Q' ? 2 : 0;
            if (!numbers(&s, v, k + 2, 0)) return 0;
            if (k) cx = v[0] + ox, cy = v[1] + oy;
            else if (prev == 'Q' || prev == 'T') cx = 2 * x - cx, cy = 2 * y - cy;
            else cx = x, cy = y;
            x = v[k] + ox;
            y = v[k + 1] + oy;
            k_path_quad(p, cx, cy, x, y);
            break;
        }
        case 'A':
            if (!numbers(&s, v, 7, 1)) return 0;
            arc(p, x, y, v[0], v[1], v[2] * K_PI / 180, v[3] != 0, v[4] != 0, v[5] + ox, v[6] + oy);
            x = v[5] + ox;
            y = v[6] + oy;
            break;
        case 'Z':
            k_path_close(p);
            x = sx;
            y = sy;
            break;
        default: return 0;
        }
        prev = c;
    }
}
