/* Pictures for the agent: a part of a page drawn again, or the window. */
#define COBJMACROS
#define INITGUID
#include "ai/share.h"

#include "platform/window.h"

#include <math.h>
#include <objbase.h>
#include <wincodec.h>

#define LONGEST 1400 /* px: enough to read small print */

/* PNG keeps letters sharp; a scanned page in it can be too much to send. */
#define HEAVY 1200000

static int encode(Share *s, const u32 *px, int w, int h, const GUID *container) {
    IWICImagingFactory *f = NULL;
    IStream *st = NULL;
    IWICBitmapEncoder *e = NULL;
    IWICBitmapFrameEncode *fr = NULL;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    HGLOBAL mem;
    int ok = 0, stride = (w * 3 + 3) & ~3;
    u8 *rows = k_try_alloc((size_t)stride * (size_t)h);
    if (!rows) return 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            u32 c = px[y * w + x];
            u8 *o = rows + y * stride + x * 3;
            o[0] = (u8)c, o[1] = (u8)(c >> 8), o[2] = (u8)(c >> 16);
        }
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f))) goto end;
    if (FAILED(CreateStreamOnHGlobal(NULL, TRUE, &st)) || FAILED(IWICImagingFactory_CreateEncoder(f, container, NULL, &e))) goto end;
    if (FAILED(IWICBitmapEncoder_Initialize(e, st, WICBitmapEncoderNoCache)) || FAILED(IWICBitmapEncoder_CreateNewFrame(e, &fr, NULL))) goto end;
    if (FAILED(IWICBitmapFrameEncode_Initialize(fr, NULL)) || FAILED(IWICBitmapFrameEncode_SetSize(fr, (UINT)w, (UINT)h))) goto end;
    if (FAILED(IWICBitmapFrameEncode_SetPixelFormat(fr, &format)) || !IsEqualGUID(&format, &GUID_WICPixelFormat24bppBGR)) goto end;
    if (FAILED(IWICBitmapFrameEncode_WritePixels(fr, (UINT)h, (UINT)stride, (UINT)(stride * h), rows))) goto end;
    if (FAILED(IWICBitmapFrameEncode_Commit(fr)) || FAILED(IWICBitmapEncoder_Commit(e)) || FAILED(GetHGlobalFromStream(st, &mem))) goto end;
    STATSTG info;
    if (FAILED(IStream_Stat(st, &info, STATFLAG_NONAME))) goto end;
    k_free(s->image);
    s->nimage = (size_t)info.cbSize.QuadPart;
    s->image = k_alloc(s->nimage);
    memcpy(s->image, GlobalLock(mem), s->nimage);
    GlobalUnlock(mem);
    ok = 1;
end:
    if (fr) IWICBitmapFrameEncode_Release(fr);
    if (e) IWICBitmapEncoder_Release(e);
    if (st) IStream_Release(st);
    if (f) IWICImagingFactory_Release(f);
    k_free(rows);
    return ok;
}

static int pack(Share *s, const u32 *px, int w, int h) {
    s->pw = w, s->ph = h;
    if (!encode(s, px, w, h, &GUID_ContainerFormatPng)) return 0;
    if (s->nimage > HEAVY && encode(s, px, w, h, &GUID_ContainerFormatJpeg)) s->jpeg = 1;
    return 1;
}

static void ring(Share *s, u32 *px, int w, int h, float cx, float cy) {
    if (cx < 0 || cy < 0 || cx >= (float)w || cy >= (float)h) return;
    s->ring_x = (int)cx, s->ring_y = (int)cy;
    for (int y = K_MAX((int)cy - 24, 0); y < h && y <= (int)cy + 24; y++)
        for (int x = K_MAX((int)cx - 24, 0); x < w && x <= (int)cx + 24; x++) {
            float d = hypotf((float)x - cx, (float)y - cy);
            if (d >= 16 && d < 20) px[y * w + x] = 0xFFE5262D;
            else if (d >= 14.5f && d < 21.5f) px[y * w + x] = 0xFFFFFFFF;
        }
}

static int page(Share *s) {
    static volatile long never;
    if (s->w <= 0 || s->h <= 0) return 0;
    float scale = LONGEST / K_MAX(s->w, s->h);
    int w = K_CLAMP((int)(s->w * scale), 1, LONGEST), h = K_CLAMP((int)(s->h * scale), 1, LONGEST), ok = 0;
    u32 *px = k_try_alloc((size_t)w * (size_t)h * 4);
    if (!px) return 0;
    for (int i = 0; i < w * h; i++) px[i] = s->paper;
    RidaTile t = {scale, (int)(s->x * scale), (int)(s->y * scale), w, h, px, w, &never};
    AcquireSRWLockShared(&s->doc->lock);
    if (s->epoch == s->doc->epoch) ok = s->doc->f->render(s->doc->d, s->page, &t) == RIDA_OK;
    ReleaseSRWLockShared(&s->doc->lock);
    if (ok && s->mark_x >= 0) ring(s, px, w, h, (s->mark_x - s->x) * scale, (s->mark_y - s->y) * scale);
    ok = ok && pack(s, px, w, h);
    k_free(px);
    return ok;
}

static int screen(Share *s) {
    HWND win = window_handle();
    RECT r;
    int ok = 0;
    if (!GetClientRect(win, &r) || r.right < 1 || r.bottom < 1) return 0;
    float k = K_MIN(1.0f, (float)LONGEST / (float)K_MAX(r.right, r.bottom));
    int w = K_MAX((int)((float)r.right * k), 1), h = K_MAX((int)((float)r.bottom * k), 1);
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0}, {{0, 0, 0, 0}}};
    void *bits = NULL;
    HDC dc = GetDC(NULL), whole = CreateCompatibleDC(dc), small = CreateCompatibleDC(dc);
    HBITMAP a = CreateCompatibleBitmap(dc, r.right, r.bottom), b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (whole && small && a && b) {
        HGDIOBJ oa = SelectObject(whole, a), ob = SelectObject(small, b);
        if (PrintWindow(win, whole, 3)) { /* only the client area, with what the GPU draws */
            SetStretchBltMode(small, HALFTONE);
            SetBrushOrgEx(small, 0, 0, NULL);
            ok = StretchBlt(small, 0, 0, w, h, whole, 0, 0, r.right, r.bottom, SRCCOPY);
            GdiFlush();
            if (ok && s->mark_x >= 0) ring(s, bits, w, h, s->mark_x * k, s->mark_y * k);
            ok = ok && pack(s, bits, w, h);
        }
        SelectObject(whole, oa);
        SelectObject(small, ob);
    }
    if (a) DeleteObject(a);
    if (b) DeleteObject(b);
    if (whole) DeleteDC(whole);
    if (small) DeleteDC(small);
    ReleaseDC(NULL, dc);
    return ok;
}

int share_picture(Share *s) {
    s->ring_x = s->ring_y = -1;
    return s->later == LATER_SCREEN ? screen(s) : page(s);
}
