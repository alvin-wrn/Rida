# Extensions

An extension is a DLL that exports one function. The whole interface is in
[`sdk/include/rida/extension.h`](../sdk/include/rida/extension.h), which is
commented; `plugins/extensions/notes` is a complete example.

```c
#include "rida/extension.h"

static const RidaApp *app;

static void hello(void *user) {
    (void)user;
    app->notify(app->ctx, "Hello");
}

static int load(const RidaApp *a) {
    static const RidaCommand c = {"hello", "Say hello", RIDA_PLACE_MENU, 'H', RIDA_MOD_CTRL | RIDA_MOD_SHIFT, hello, NULL};
    app = a;
    app->add_command(app->ctx, &c);
    return 1;
}

static void unload(void) {}

static int event(const RidaEvent *e) {
    if (e->type == RIDA_EVENT_DOCUMENT_OPENED) app->log(app->ctx, e->title);
    return 0;
}

const RidaExtension *rida_extension_entry(uint32_t abi) {
    static const RidaExtension x = {RIDA_EXTENSION_ABI, sizeof(RidaExtension), "hello", "1.0.0", load, unload, event};
    return abi == RIDA_EXTENSION_ABI ? &x : NULL;
}
```

Put it in `plugins/extensions/hello/src/hello.c` with a `plugin.json` beside
`src`, and `build.bat hello` builds it.

## What it can do

- **React**: a document opened, closed, moved or changed on disk; page, selection, zoom,
  theme or language changed; a link or a key pressed. For the last two, return 1
  to keep the app from handling them.
- **Add commands**, with a shortcut, to the menu or to the bar over selected text.
- **Add views**: a tab in the side panel, a page in the main navigation, or its
  section in Settings. A view describes its controls and the app draws them, so
  it matches every theme.
- **Read** the document's text, page and selection, and open another one.
- **Keep** its own settings.

## Rules

- Everything runs on the UI thread. Anything that may take more than a couple of
  milliseconds goes in `run_async`.
- Icons are SVG paths in a 24x24 box, drawn as 1.6 strokes. Never characters.
- An extension has the same rights as the app. Yours will be read before it is
  accepted: no obfuscated code, no binaries, and say in the README what it sends
  over the network, if anything.
