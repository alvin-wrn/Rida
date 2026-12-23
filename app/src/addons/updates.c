#include "addons/updates.h"

#include "core/i18n.h"
#include "core/log.h"
#include "core/settings.h"
#include "ui/ui.h"
#include "views/views.h"

#include <stdio.h>

#define EVERY 86400.0

static int running;           /* how many are being installed together, 0 = none */
static char names[200];       /* of those */

int updates_look(void) { return setting_num("updates.look", 1) != 0; }
void updates_look_set(int on) { setting_set_num("updates.look", on); }
int updates_by_itself(void) { return setting_num("updates.auto", 1) != 0; }
void updates_by_itself_set(int on) { setting_set_num("updates.auto", on); }
int updates_running(void) { return running; }

Addon *update_for(const Addon *a) {
    Addon *c = catalog_find(a->id);
    return c && c->kind == a->kind && version_compare(c->version, a->version) > 0 ? c : NULL;
}

int updates_count(void) {
    int n = 0;
    for (int i = 0; i < addons_count(); i++) n += update_for(addons_at(i)) != NULL;
    return n;
}

void update_install(const Addon *a) {
    Addon *c = update_for(a);
    if (c) catalog_install(c, addon_in_use(a));
}

void updates_install(void) {
    if (running || catalog_busy()) return;
    names[0] = 0;
    for (int i = 0; i < addons_count(); i++) {
        const Addon *a = addons_at(i);
        if (!update_for(a)) continue;
        size_t n = strlen(names);
        snprintf(names + n, sizeof(names) - n, "%s%s", n ? ", " : "", a->name);
        running++;
        update_install(a);
    }
}

static void see(void *user) {
    (void)user;
    app_show_updates();
}

static void tell(int n) {
    char s[240], k[16];
    snprintf(k, sizeof(k), "%d", n);
    ui_toast_offer(n == 1 ? T(UPDATES_FOUND_ONE) : tr_fill(s, sizeof(s), T(UPDATES_FOUND), k, NULL), T(UPDATES_SEE), see, NULL);
}

void updates_step(void) {
    static double next;
    static int asked, starting = 1;
    char s[260];
    if (running && !catalog_busy()) {
        int left = updates_count();
        if (left) ui_toast_offer(T(UPDATES_FAILED), T(UPDATES_SEE), see, NULL);
        else ui_toast(tr_fill(s, sizeof(s), T(UPDATED), names, NULL));
        running = 0;
    }
    if (!asked && ui.time >= next && updates_look()) {
        next = ui.time + EVERY;
        asked = 1;
        if (catalog_state() != CATALOG_LOADING) catalog_refresh();
    }
    if (!asked || catalog_state() == CATALOG_LOADING || catalog_busy()) return;
    asked = 0;
    int n = catalog_state() == CATALOG_READY ? updates_count() : 0;
    if (n) app_log("updates: %d add-ons have a newer version", n);
    /* later on somebody may be in the middle of something with them */
    if (n && starting && updates_by_itself()) updates_install();
    else if (n) tell(n);
    starting = 0;
}
