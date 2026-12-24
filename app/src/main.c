/*
 * Rida.exe [document] [--data FOLDER] [--catalog URL|FOLDER] [--releases URL|FOLDER]
 *          [--render auto|gpu|cpu]
 *
 * Rida.exe --mcp [--data FOLDER] is not the reader: see ai/ai.h.
 *
 * --data, --catalog and --releases exist for development: a separate profile, and
 * the catalog and the new versions read from a local folder instead of the
 * repository. --after PROCESS is what an update uses to open the app again.
 */
#include "addons/addons.h"
#include "addons/extensions.h"
#include "addons/formats.h"
#include "addons/place.h"
#include "ai/ai.h"
#include "ai/talk.h"
#include "app_version.h"
#include "core/crash.h"
#include "core/fonts.h"
#include "core/i18n.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/settings.h"
#include "library/inspect.h"
#include "library/library.h"
#include "platform/defaults.h"
#include "platform/watcher.h"
#include "platform/window.h"
#include "program/program.h"
#include "render/gfx.h"
#include "views/reader.h"
#include "views/reading_style.h"
#include "views/views.h"

#include <objbase.h>
#include <shellapi.h>

static void drop(const wchar_t *path) {
    const wchar_t *ext = wcsrchr(path, L'.');
    if (setup_needed()) return;
    if (ext && (!_wcsicmp(ext, L".ttf") || !_wcsicmp(ext, L".otf"))) font_install(path);
    else app_open_document(path);
}

static int closing(void) {
    ai_stop(); /* whoever is listening is told */
    extensions_emit_text(RIDA_EVENT_APP_CLOSING, NULL);
    reader_close(); /* remembers the position */
    extensions_stop_all();
    inspect_stop();
    settings_save();
    books_save();
    return 1;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, wchar_t *cmd, int show) {
    int argc;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const wchar_t *data = NULL, *document = NULL;
    char *catalog = NULL;
    int mode = -1, bridge = 0;
    (void)inst, (void)prev, (void)cmd, (void)show;
    for (int i = 1; i < argc; i++) {
        if (!wcscmp(argv[i], L"--mcp")) bridge = 1;
        else if (!wcscmp(argv[i], L"--data") && i + 1 < argc) data = argv[++i];
        else if (!wcscmp(argv[i], L"--catalog") && i + 1 < argc) catalog = k_wide_to_utf8(argv[++i]);
        else if (!wcscmp(argv[i], L"--after") && i + 1 < argc) program_wait(argv[++i]);
        else if (!wcscmp(argv[i], L"--releases") && i + 1 < argc) {
            char *from = k_wide_to_utf8(argv[++i]);
            program_location(from);
            k_free(from);
        } else if (!wcscmp(argv[i], L"--render") && i + 1 < argc) i++, mode = !wcscmp(argv[i], L"cpu") ? GFX_CPU : !wcscmp(argv[i], L"gpu") ? GFX_GPU : GFX_AUTO;
        else document = argv[i];
    }
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    paths_init(data);
    if (bridge) return ai_bridge();
    wchar_t full[1024];
    if (document && !GetFullPathNameW(document, 1024, full, NULL)) document = NULL;
    u64 id = k_hash(path_data_dir(), wcslen(path_data_dir()) * sizeof(wchar_t), 0) | 1;
    if (window_hand_over(id, document ? full : NULL)) return 0;
    crash_init();
    settings_load();
    style_load();
    books_load();
    fonts_start();
    app_log("Rida %s", APP_VERSION);
    addons_load();
    catalog_location(catalog);
    int setup = setup_needed();
    WindowEvents ev = {app_frame, drop, closing};
    if (!window_create(&ev, setup ? 560 : 1180, setup ? 640 : 780, !setup)) return 1;
    window_claim(id);
    jobs_init();
    app_log("%d workers", jobs_workers());
    if (!data) defaults_start(); /* a profile for tests leaves Windows as it is */
    if (!gfx_init(window_handle(), mode >= 0 ? (GfxMode)mode : (GfxMode)(int)setting_num("renderer", GFX_AUTO), setting("renderer.gpu", NULL))) return 1;
    window_translucency((float)setting_num("opacity", 1), setting_num("blur", 0) != 0);
    if (!setup) {
        if (place_missing()) ui_toast(T(PLACE_GONE));
        formats_update();
        library_init();
        extensions_start_all();
        extensions_emit_text(RIDA_EVENT_APP_READY, NULL);
        if (document) app_open_document(full);
        ai_start();
    }
    int code = window_loop();
    talk_save_now();
    library_stop();
    watcher_stop();
    jobs_shutdown();
    gfx_shutdown();
    settings_save();
    program_again(argc, argv);
    ExitProcess((UINT)code);
}
