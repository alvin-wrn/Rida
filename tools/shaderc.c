/*
 * Compiles app/src/render/ui_shader.hlsl into ui_shader.h with the compiler that
 * ships with Windows. Only needed after editing the shader: the result is kept
 * in the repository so that neither the build nor the app depend on it.
 *
 *   build.bat shaderc && build\release\tools\shaderc.exe
 */
#include "kit/io.h"

#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3dcompiler.h>
#include <stdio.h>

int main(void) {
    size_t n;
    char *src = (char *)k_file_load(L"app/src/render/ui_shader.hlsl", &n);
    HMODULE m = LoadLibraryExW(L"d3dcompiler_47.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    pD3DCompile compile = m ? (pD3DCompile)(void (*)(void))GetProcAddress(m, "D3DCompile") : NULL;
    if (!src || !compile) {
        puts("shader source or d3dcompiler_47.dll not found");
        return 1;
    }
    KBuf out = {0};
    k_buf_str(&out, "/* Generated from ui_shader.hlsl by tools/shaderc.c. Do not edit. */\n");
    static const char *const names[2][2] = {{"vs", "vs_4_0"}, {"ps", "ps_4_0"}};
    for (int i = 0; i < 2; i++) {
        ID3DBlob *code = NULL, *err = NULL;
        HRESULT hr = compile(src, n, "ui_shader.hlsl", NULL, NULL, names[i][0], names[i][1], 1 << 15 /* O3 */, 0, &code, &err);
        if (err) printf("%s\n", (char *)ID3D10Blob_GetBufferPointer(err));
        if (FAILED(hr)) return 1;
        const u8 *p = ID3D10Blob_GetBufferPointer(code);
        size_t len = ID3D10Blob_GetBufferSize(code);
        k_buf_fmt(&out, "static const unsigned char ui_shader_%s[%u] = {", names[i][0], (unsigned)len);
        for (size_t k = 0; k < len; k++) k_buf_fmt(&out, "%s%u,", k % 24 ? "" : "\n    ", p[k]);
        k_buf_str(&out, "\n};\n");
        printf("%s: %u bytes\n", names[i][0], (unsigned)len);
    }
    return !k_file_save(L"app/src/render/ui_shader.h", out.data, out.len);
}
