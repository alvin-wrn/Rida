/*
 * Direct3D 11 back end. The window image lives in a texture of ours ("canvas"),
 * so a frame only repaints its dirty rectangles and copies it to the swap chain.
 */
#define COBJMACROS
#define INITGUID
#include "render/gfx.h"

#include "render/ui_shader.h"

#include <stdio.h>

#include <d3d11.h>
#include <dxgi1_6.h>

static HMODULE lib;
static LUID wanted;
static int particular;
static ID3D11Device *dev;
static ID3D11DeviceContext *ctx;
static IDXGISwapChain1 *chain;

/* DirectComposition lets the window be translucent. Its header is C++ only, so
 * the few methods used are called by their place in the interface. */
typedef struct Com { void (**vt)(void); } Com;
enum { DEVICE_COMMIT = 3, DEVICE_TARGET = 6, DEVICE_VISUAL = 7, TARGET_ROOT = 3, VISUAL_CONTENT = 15 };
static const GUID IID_CompositionDevice = {0xC37EA93A, 0xE7AA, 0x450D, {0xB1, 0x6F, 0x97, 0x46, 0xCB, 0x04, 0x07, 0xF3}};
static Com *comp, *comp_target, *comp_visual;
static ID3D11Texture2D *canvas;
static ID3D11RenderTargetView *target;
static ID3D11VertexShader *vs;
static ID3D11PixelShader *ps;
static ID3D11InputLayout *layout;
static ID3D11Buffer *instances, *view;
static ID3D11SamplerState *sampler;
static ID3D11BlendState *blend;
static ID3D11RasterizerState *raster;
static int capacity, cw, ch;

#define RELEASE(p)                        \
    do {                                  \
        if (p) IUnknown_Release((IUnknown *)(p)); \
        (p) = NULL;                       \
    } while (0)

static void shutdown(void) {
    if (ctx) ID3D11DeviceContext_ClearState(ctx);
    RELEASE(target);
    RELEASE(canvas);
    RELEASE(raster);
    RELEASE(blend);
    RELEASE(sampler);
    RELEASE(view);
    RELEASE(instances);
    RELEASE(layout);
    RELEASE(ps);
    RELEASE(vs);
    RELEASE(comp_visual);
    RELEASE(comp_target);
    RELEASE(comp);
    RELEASE(chain);
    if (ctx) ID3D11DeviceContext_Flush(ctx);
    RELEASE(ctx);
    RELEASE(dev);
    capacity = 0;
}

static int compose(IDXGIDevice1 *dxgi, IDXGIFactory2 *factory, HWND window, const DXGI_SWAP_CHAIN_DESC1 *desc) {
    typedef HRESULT(WINAPI *Create)(IUnknown *, REFIID, void **);
    typedef HRESULT(STDMETHODCALLTYPE *Target)(Com *, HWND, BOOL, Com **);
    typedef HRESULT(STDMETHODCALLTYPE *Get)(Com *, Com **);
    typedef HRESULT(STDMETHODCALLTYPE *Set)(Com *, void *);
    typedef HRESULT(STDMETHODCALLTYPE *Do)(Com *);
    HMODULE m = LoadLibraryExW(L"dcomp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    Create create = m ? (Create)(void (*)(void))GetProcAddress(m, "DCompositionCreateDevice") : NULL;
    DXGI_SWAP_CHAIN_DESC1 s = *desc;
    s.Scaling = DXGI_SCALING_STRETCH;
    s.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    if (create && SUCCEEDED(create((IUnknown *)dxgi, &IID_CompositionDevice, (void **)&comp)) &&
        SUCCEEDED(IDXGIFactory2_CreateSwapChainForComposition(factory, (IUnknown *)dev, &s, NULL, &chain)) &&
        SUCCEEDED(((Target)comp->vt[DEVICE_TARGET])(comp, window, TRUE, &comp_target)) &&
        SUCCEEDED(((Get)comp->vt[DEVICE_VISUAL])(comp, &comp_visual)) &&
        SUCCEEDED(((Set)comp_visual->vt[VISUAL_CONTENT])(comp_visual, chain)) &&
        SUCCEEDED(((Set)comp_target->vt[TARGET_ROOT])(comp_target, comp_visual)) && SUCCEEDED(((Do)comp->vt[DEVICE_COMMIT])(comp)))
        return 1;
    RELEASE(comp_visual);
    RELEASE(comp_target);
    RELEASE(comp);
    RELEASE(chain);
    return 0;
}

static int create_chain(HWND window) {
    IDXGIDevice1 *dxgi = NULL;
    IDXGIAdapter *ad = NULL;
    IDXGIFactory2 *factory = NULL;
    int ok = 0;
    if (FAILED(ID3D11Device_QueryInterface(dev, &IID_IDXGIDevice1, (void **)&dxgi))) return 0;
    IDXGIDevice1_SetMaximumFrameLatency(dxgi, 1);
    if (SUCCEEDED(IDXGIDevice1_GetAdapter(dxgi, &ad))) {
        DXGI_ADAPTER_DESC d;
        if (SUCCEEDED(IDXGIAdapter_GetDesc(ad, &d))) {
            char *name = k_wide_to_utf8(d.Description);
            gfx_set_adapter(name);
            /* Microsoft's software rasteriser: ours is lighter */
            int software = d.VendorId == 0x1414 && d.DeviceId == 0x8c;
            k_free(name);
            if (software) goto done;
        }
        if (SUCCEEDED(IDXGIAdapter_GetParent(ad, &IID_IDXGIFactory2, (void **)&factory))) {
            DXGI_SWAP_CHAIN_DESC1 s;
            memset(&s, 0, sizeof(s));
            s.Width = s.Height = 8;
            s.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            s.SampleDesc.Count = 1;
            s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            s.BufferCount = 2;
            s.Scaling = DXGI_SCALING_NONE;
            s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            s.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            ok = compose(dxgi, factory, window, &s) ||
                 SUCCEEDED(IDXGIFactory2_CreateSwapChainForHwnd(factory, (IUnknown *)dev, window, &s, NULL, NULL, &chain));
            if (ok) IDXGIFactory2_MakeWindowAssociation(factory, window, DXGI_MWA_NO_ALT_ENTER);
        }
    }
done:
    RELEASE(factory);
    RELEASE(ad);
    RELEASE(dxgi);
    return ok;
}

/* ---- choosing the card ---- */

static IDXGIFactory1 *factory_new(void) {
    typedef HRESULT(WINAPI *Create)(REFIID, void **);
    static HMODULE dxgi;
    IDXGIFactory1 *f = NULL;
    if (!dxgi) dxgi = LoadLibraryExW(L"dxgi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    Create create = dxgi ? (Create)(void (*)(void))GetProcAddress(dxgi, "CreateDXGIFactory1") : NULL;
    return create && SUCCEEDED(create(&IID_IDXGIFactory1, (void **)&f)) ? f : NULL;
}

static int same(LUID a, LUID b) { return a.LowPart == b.LowPart && a.HighPart == b.HighPart; }

/* Asking does not wake up a card that is asleep. */
int gfx_d3d11_list(GfxAdapter *v, int max) {
    IDXGIFactory1 *f = factory_new();
    IDXGIFactory6 *f6 = NULL;
    IDXGIAdapter1 *a;
    int n = 0;
    if (!f) return 0;
    for (UINT i = 0; n < max && SUCCEEDED(IDXGIFactory1_EnumAdapters1(f, i, &a)); i++) {
        DXGI_ADAPTER_DESC1 d;
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(a, &d)) && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            GfxAdapter *g = &v[n++];
            memset(g, 0, sizeof(*g));
            char *name = k_wide_to_utf8(d.Description);
            k_strlcpy(g->name, name, sizeof(g->name));
            k_free(name);
            snprintf(g->key, sizeof(g->key), "%04x:%04x", d.VendorId, d.DeviceId);
            g->luid = d.AdapterLuid;
            g->memory = d.DedicatedVideoMemory;
        }
        RELEASE(a);
    }
    if (SUCCEEDED(IDXGIFactory1_QueryInterface(f, &IID_IDXGIFactory6, (void **)&f6))) {
        for (int fast = 0; fast < 2; fast++) {
            DXGI_ADAPTER_DESC1 d;
            DXGI_GPU_PREFERENCE p = fast ? DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE : DXGI_GPU_PREFERENCE_MINIMUM_POWER;
            if (FAILED(IDXGIFactory6_EnumAdapterByGpuPreference(f6, 0, p, &IID_IDXGIAdapter1, (void **)&a))) continue;
            if (SUCCEEDED(IDXGIAdapter1_GetDesc1(a, &d)))
                for (int i = 0; i < n; i++)
                    if (same(v[i].luid, d.AdapterLuid)) *(fast ? &v[i].fast : &v[i].saver) = 1;
            RELEASE(a);
        }
        RELEASE(f6);
    } else if (n) { /* before Windows 10 1803: the first one is the one of the screen */
        v[0].saver = 1;
        int best = 0;
        for (int i = 1; i < n; i++)
            if (v[i].memory > v[best].memory) best = i;
        v[best].fast = 1;
    }
    RELEASE(f);
    return n;
}

int gfx_d3d11_of_screen(HMONITOR m, LUID *luid) {
    IDXGIFactory1 *f = factory_new();
    IDXGIAdapter1 *a;
    int found = 0;
    for (UINT i = 0; f && !found && SUCCEEDED(IDXGIFactory1_EnumAdapters1(f, i, &a)); i++) {
        IDXGIOutput *o;
        DXGI_ADAPTER_DESC1 d;
        for (UINT k = 0; !found && SUCCEEDED(IDXGIAdapter1_EnumOutputs(a, k, &o)); k++) {
            DXGI_OUTPUT_DESC od;
            found = SUCCEEDED(IDXGIOutput_GetDesc(o, &od)) && od.Monitor == m && SUCCEEDED(IDXGIAdapter1_GetDesc1(a, &d));
            if (found) *luid = d.AdapterLuid;
            RELEASE(o);
        }
        RELEASE(a);
    }
    RELEASE(f);
    return found;
}

void gfx_d3d11_use(const LUID *luid) {
    particular = luid != NULL;
    if (luid) wanted = *luid;
}

static IDXGIAdapter1 *find_card(const LUID *luid) {
    IDXGIFactory1 *f = luid ? factory_new() : NULL;
    IDXGIAdapter1 *a = NULL;
    for (UINT i = 0; f && SUCCEEDED(IDXGIFactory1_EnumAdapters1(f, i, &a)); i++) {
        DXGI_ADAPTER_DESC1 d;
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(a, &d)) && same(d.AdapterLuid, *luid)) break;
        RELEASE(a);
    }
    RELEASE(f);
    return a;
}

typedef struct Prepared { ID3D11Device *dev; ID3D11DeviceContext *ctx; } Prepared;
static Prepared *prepared;

static int make(const LUID *luid, ID3D11Device **device, ID3D11DeviceContext **context) {
    if (!lib) lib = LoadLibraryExW(L"d3d11.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    PFN_D3D11_CREATE_DEVICE create = lib ? (PFN_D3D11_CREATE_DEVICE)(void (*)(void))GetProcAddress(lib, "D3D11CreateDevice") : NULL;
    if (!create) return 0;
    static const D3D_FEATURE_LEVEL want[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    IDXGIAdapter1 *card = find_card(luid);
    HRESULT made = create((IDXGIAdapter *)card, card ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, NULL,
                          D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED, want, 3, D3D11_SDK_VERSION, device, NULL, context);
    RELEASE(card);
    return SUCCEEDED(made);
}

void *gfx_d3d11_prepare(const LUID *luid) {
    Prepared *p = k_alloc(sizeof(*p));
    if (make(luid, &p->dev, &p->ctx)) return p;
    k_free(p);
    return NULL;
}

void gfx_d3d11_adopt(void *made) {
    if (prepared) {
        RELEASE(prepared->ctx);
        RELEASE(prepared->dev);
        k_free(prepared);
    }
    prepared = made;
}

static int init(HWND window) {
    if (prepared) {
        dev = prepared->dev;
        ctx = prepared->ctx;
        k_free(prepared);
        prepared = NULL;
    } else if (!make(particular ? &wanted : NULL, &dev, &ctx)) {
        return 0;
    }
    static const D3D11_INPUT_ELEMENT_DESC el[] = {
        {"DST", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"UV", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"CLIP", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"SHAPE", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 52, D3D11_INPUT_PER_INSTANCE_DATA, 1}};
    D3D11_BUFFER_DESC b;
    memset(&b, 0, sizeof(b));
    b.ByteWidth = 16;
    b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SAMPLER_DESC s;
    memset(&s, 0, sizeof(s));
    s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    s.MaxLOD = D3D11_FLOAT32_MAX;
    D3D11_BLEND_DESC bl;
    memset(&bl, 0, sizeof(bl));
    bl.RenderTarget[0].BlendEnable = TRUE;
    bl.RenderTarget[0].SrcBlend = bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bl.RenderTarget[0].DestBlend = bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bl.RenderTarget[0].BlendOp = bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_RASTERIZER_DESC r;
    memset(&r, 0, sizeof(r));
    r.FillMode = D3D11_FILL_SOLID;
    r.CullMode = D3D11_CULL_NONE;
    r.ScissorEnable = TRUE;
    r.DepthClipEnable = TRUE;
    if (FAILED(ID3D11Device_CreateVertexShader(dev, ui_shader_vs, sizeof(ui_shader_vs), NULL, &vs)) ||
        FAILED(ID3D11Device_CreatePixelShader(dev, ui_shader_ps, sizeof(ui_shader_ps), NULL, &ps)) ||
        FAILED(ID3D11Device_CreateInputLayout(dev, el, K_COUNT(el), ui_shader_vs, sizeof(ui_shader_vs), &layout)) ||
        FAILED(ID3D11Device_CreateBuffer(dev, &b, NULL, &view)) || FAILED(ID3D11Device_CreateSamplerState(dev, &s, &sampler)) ||
        FAILED(ID3D11Device_CreateBlendState(dev, &bl, &blend)) || FAILED(ID3D11Device_CreateRasterizerState(dev, &r, &raster)) ||
        !create_chain(window)) {
        shutdown();
        return 0;
    }
    return 1;
}

static int resize(int w, int h) {
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    RELEASE(target);
    RELEASE(canvas);
    D3D11_TEXTURE2D_DESC d;
    memset(&d, 0, sizeof(d));
    d.Width = (UINT)w;
    d.Height = (UINT)h;
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.BindFlags = D3D11_BIND_RENDER_TARGET;
    cw = w;
    ch = h;
    float v[4] = {1 / (float)w, 1 / (float)h, 0, 0};
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)view, 0, NULL, v, 0, 0);
    return SUCCEEDED(IDXGISwapChain1_ResizeBuffers(chain, 0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0)) &&
           SUCCEEDED(ID3D11Device_CreateTexture2D(dev, &d, NULL, &canvas)) &&
           SUCCEEDED(ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)canvas, NULL, &target));
}

typedef struct Tex {
    ID3D11Texture2D *t;
    ID3D11ShaderResourceView *v;
} Tex;

static void texture_destroy(GfxTexture *t) {
    Tex *x = t->impl;
    if (!x) return;
    RELEASE(x->v);
    RELEASE(x->t);
    k_free(x);
    t->impl = NULL;
}

static int texture_create(GfxTexture *t) {
    D3D11_TEXTURE2D_DESC d;
    memset(&d, 0, sizeof(d));
    d.Width = (UINT)t->w;
    d.Height = (UINT)t->h;
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = t->alpha_only ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    Tex *x = k_alloc(sizeof(*x));
    t->impl = x;
    if (SUCCEEDED(ID3D11Device_CreateTexture2D(dev, &d, NULL, &x->t)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)x->t, NULL, &x->v)))
        return 1;
    texture_destroy(t);
    return 0;
}

static void texture_update(GfxTexture *t, KRect r, const void *px, int stride) {
    Tex *x = t->impl;
    D3D11_BOX b = {(UINT)r.x0, (UINT)r.y0, 0, (UINT)r.x1, (UINT)r.y1, 1};
    if (x) ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)x->t, 0, &b, px, (UINT)stride, 0);
}

static int upload(const GfxFrame *f) {
    if (f->n > capacity) {
        RELEASE(instances);
        capacity = K_MAX(f->n * 2, 2048);
        D3D11_BUFFER_DESC b;
        memset(&b, 0, sizeof(b));
        b.ByteWidth = (UINT)((size_t)capacity * sizeof(GfxQuad));
        b.Usage = D3D11_USAGE_DYNAMIC;
        b.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        b.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(ID3D11Device_CreateBuffer(dev, &b, NULL, &instances))) {
            capacity = 0;
            return 0;
        }
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)instances, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return 0;
    memcpy(m.pData, f->quads, (size_t)f->n * sizeof(GfxQuad));
    ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)instances, 0);
    return 1;
}

static int touches(const GfxQuad *q, const KRect *r) {
    float g = q->kind == QUAD_SHADOW ? q->blur : 0;
    return q->x - g < (float)r->x1 && q->x + q->w + g > (float)r->x0 && q->y - g < (float)r->y1 && q->y + q->h + g > (float)r->y0;
}

static int draw(const GfxFrame *f, const KRect *dirty, int n, int vsync) {
    if (!target || (f->n && !upload(f))) return 0;
    UINT stride = sizeof(GfxQuad), offset = 0;
    D3D11_VIEWPORT vp = {0, 0, (float)cw, (float)ch, 0, 1};
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &target, NULL);
    ID3D11DeviceContext_OMSetBlendState(ctx, blend, NULL, 0xffffffff);
    ID3D11DeviceContext_RSSetState(ctx, raster);
    ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(ctx, layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_VSSetShader(ctx, vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(ctx, ps, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(ctx, 0, 1, &view);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &sampler);
    if (instances) ID3D11DeviceContext_IASetVertexBuffers(ctx, 0, 1, &instances, &stride, &offset);

    /* quad 0 is the background. It replaces what was there instead of covering
     * it, since it may be translucent. */
    int ground = gfx_is_ground(f);
    for (int d = 0; d < n; d++) {
        D3D11_RECT sc = {dirty[d].x0, dirty[d].y0, dirty[d].x1, dirty[d].y1};
        ID3D11DeviceContext_RSSetScissorRects(ctx, 1, &sc);
        GfxTexture *bound = NULL;
        if (ground) {
            ID3D11DeviceContext_OMSetBlendState(ctx, NULL, NULL, 0xffffffff);
            ID3D11DeviceContext_DrawInstanced(ctx, 4, 1, 0, 0);
            ID3D11DeviceContext_OMSetBlendState(ctx, blend, NULL, 0xffffffff);
        }
        for (int i = ground; i < f->n;) {
            if (!touches(&f->quads[i], &dirty[d])) {
                i++;
                continue;
            }
            int start = i;
            GfxTexture *t = f->textures[i];
            while (i < f->n && touches(&f->quads[i], &dirty[d]) && (!f->textures[i] || !t || f->textures[i] == t)) {
                if (!t) t = f->textures[i];
                i++;
            }
            if (t && !t->impl) continue; /* of a card that is no longer used */
            if (t && t != bound) {
                Tex *x = t->impl;
                ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &x->v);
                bound = t;
            }
            ID3D11DeviceContext_DrawInstanced(ctx, 4, (UINT)(i - start), 0, (UINT)start);
        }
    }
    ID3D11Texture2D *back = NULL;
    if (FAILED(IDXGISwapChain1_GetBuffer(chain, 0, &IID_ID3D11Texture2D, (void **)&back))) return 0;
    ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)back, (ID3D11Resource *)canvas);
    RELEASE(back);
    RECT rects[16];
    for (int i = 0; i < n && i < 16; i++) {
        rects[i].left = dirty[i].x0;
        rects[i].top = dirty[i].y0;
        rects[i].right = dirty[i].x1;
        rects[i].bottom = dirty[i].y1;
    }
    DXGI_PRESENT_PARAMETERS pp = {(UINT)n, rects, NULL, NULL};
    HRESULT hr = IDXGISwapChain1_Present1(chain, vsync ? 1 : 0, 0, &pp);
    return hr != DXGI_ERROR_DEVICE_REMOVED && hr != DXGI_ERROR_DEVICE_RESET;
}

const GfxBackend gfx_d3d11 = {"Direct3D 11", init, shutdown, resize, texture_create, texture_update, texture_destroy, draw};
