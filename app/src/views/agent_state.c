#include "views/agent_state.h"

#include "ai/ai.h"
#include "core/i18n.h"
#include "ui/icon.h"

#include <math.h>

void agent_dots(R r, float size, u32 color) {
    float step = size * 1.75f, x = r.x + (r.w - size - 2 * step) / 2, y = r.y + (r.h - size) / 2 + size * 0.35f;
    ui.animating = 1;
    for (int i = 0; i < 3; i++) {
        float t = (float)fmod(ui.time / 1.15 - i * 0.14 + 1, 1), up = t < 0.5f ? sinf(t * 2 * (float)K_PI) : 0;
        ui_fill(r_make(x + step * (float)i, y - up * size * 0.95f, size, size), ui_alpha(color, 0.5f + 0.5f * up), size / 2);
    }
}

int agent_thinks(const Talk *t) {
    const TalkMessage *m = talk_waiting(t);
    return m && m->given && ai_level() == AI_PART && ai_agent() == AGENT_THINKING;
}

const char *agent_says(void) {
    if (ai_level() != AI_PART) return T(AI_STATE_OFF);
    switch (ai_agent()) {
    case AGENT_LISTENING: return T(AI_STATE_LISTENING);
    case AGENT_FOLLOWING: return T(ONLY_FOLLOWING_YOU);
    case AGENT_THINKING: return talk_taken() ? T(THINKING) : T(AI_STATE_THINKING);
    case AGENT_AWAY: return T(AI_STATE_AWAY);
    default: return T(AI_STATE_NONE);
    }
}

void agent_presence(R r) {
    Agent a = ai_level() == AI_PART ? ai_agent() : AGENT_NONE;
    R sign = r_left(&r, 22);
    u32 color = a == AGENT_LISTENING || a == AGENT_THINKING ? theme.accent : theme.muted;
    if (a == AGENT_THINKING) {
        agent_dots(r_make(sign.x, sign.y, 17, sign.h), 4, color);
    } else {
        R dot = r_center(r_make(sign.x, sign.y, 16, sign.h), 8, 8);
        if (a == AGENT_LISTENING) ui_fill(r_inset(dot, -4, -4), ui_alpha(color, 0.28f), 8);
        ui_fill(dot, a == AGENT_LISTENING ? color : ui_alpha(color, 0.55f), 4);
    }
    ui_text(r, agent_says(), FONT_SMALL, color, UI_LEFT);
}

float agent_tail(const Talk *t, const char *who, R r, int draw) {
    const TalkMessage *m = talk_waiting(t);
    const char *why = NULL;
    if (!m || ai_level() != AI_PART) return 0;
    if (agent_thinks(t)) {
        if (!draw) return 54;
        ui_text(r_make(r.x + 10, r.y + 5, r.w - 20, 18), who ? who : T(AI_AGENT), FONT_SMALL, theme.accent, UI_LEFT);
        agent_dots(r_make(r.x + 10, r.y + 26, 28, 20), 6.5f, theme.accent);
        return 54;
    }
    Agent a = ai_agent();
    if (m->given && a == AGENT_AWAY) why = T(SEEN_WITHOUT_ANSWER);
    else if (!m->given && a != AGENT_LISTENING && a != AGENT_NONE) why = T(NOT_SEEN_YET);
    if (!why) return 0;
    if (!draw) return ui_text_measure(r.w - 44, why, FONT_SMALL, 0) + 14;
    ui_icon(r_make(r.x + 10, r.y + 4, 18, 18), ICON_CLOCK, 15, theme.muted);
    return ui_text_wrap(r_make(r.x + 34, r.y + 5, r.w - 44, 0), why, FONT_SMALL, theme.muted, 0) + 14;
}
