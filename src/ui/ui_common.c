// Shared launcher UI helpers (see ui.h).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ui/ui.h"

void ui_input_update(UiInput *in, unsigned held, double now)
{
    in->swallow &= held;   // a swallowed button counts again once released
    held &= ~in->swallow;
    unsigned down = held & ~in->held;
    in->pressed = down;
    for (int b = 0; b < 16; b++) {
        unsigned bit = 1u << b;
        if (down & bit) {
            in->down_at[b] = now;
            in->next_rep[b] = now + 0.35;
        } else if ((held & bit) && (bit & (UI_B_UP | UI_B_DOWN | UI_B_LEFT | UI_B_RIGHT)) && now >= in->next_rep[b]) {
            in->pressed |= bit;
            in->next_rep[b] = now + 0.09;
        }
    }
    in->held = held;
}

float ui_ease_out(float t)
{
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float u = 1 - t;
    return 1 - u * u * u;
}

float ui_ease_in_out(float t)
{
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return t < 0.5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2;
}

float ui_approach(float cur, float target, float rate, float dt)
{
    return target + (cur - target) * expf(-rate * dt);
}

void ui_draw_background(double t, float alpha)
{
    ui_push(0, 0, 1, 0, 0, alpha);
    ui_rect(0, 0, 1920, 1080, 0, ui_rgba(9, 12, 26, 1), ui_rgba(24, 18, 48, 1));
    // drifting soft lights: fixed seeds, slow Lissajous paths
    static const struct {
        float x, y, r, sx, sy, ph;
        int c;
    } k[] = {
        {300, 260, 420, 0.021f, 0.017f, 0.0f, 0},  {1500, 200, 380, 0.015f, 0.023f, 1.3f, 1},
        {1650, 820, 460, 0.019f, 0.013f, 2.1f, 2}, {420, 880, 360, 0.024f, 0.019f, 3.7f, 1},
        {960, 540, 520, 0.011f, 0.014f, 4.4f, 0},  {1180, 980, 300, 0.027f, 0.021f, 5.2f, 2},
        {760, 120, 260, 0.031f, 0.025f, 0.8f, 2},
    };
    static const UiColor cols[3] = {{0.33f, 0.45f, 1.0f, 1}, {0.62f, 0.36f, 1.0f, 1}, {0.20f, 0.75f, 0.85f, 1}};
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        float x = k[i].x + 140 * sinf((float)t * k[i].sx * 6.283f + k[i].ph);
        float y = k[i].y + 90 * cosf((float)t * k[i].sy * 6.283f + k[i].ph * 1.7f);
        UiColor c = cols[k[i].c];
        c.a = 0.085f + 0.03f * sinf((float)t * 0.2f + k[i].ph);
        ui_circle(x, y, k[i].r, k[i].r * 0.9f, c);
    }
    // vignette: darker edges, top and bottom
    ui_rect(0, 0, 1920, 220, 0, ui_rgba(5, 6, 14, 0.55f), ui_rgba(5, 6, 14, 0));
    ui_rect(0, 860, 1920, 220, 0, ui_rgba(5, 6, 14, 0), ui_rgba(5, 6, 14, 0.6f));
    ui_pop();
}

static void button_style(unsigned b, const char **sym, UiColor *c)
{
    switch (b) {
    case UI_B_CROSS:
        *sym = "\xC3\x97";   // ×
        *c = ui_rgba(124, 152, 255, 1);
        break;
    case UI_B_CIRCLE:
        *sym = "\xE2\x97\x8B";   // ○
        *c = ui_rgba(255, 102, 116, 1);
        break;
    case UI_B_TRIANGLE:
        *sym = "\xE2\x96\xB3";   // △
        *c = ui_rgba(80, 214, 166, 1);
        break;
    case UI_B_SQUARE:
        *sym = "\xE2\x96\xA1";   // □
        *c = ui_rgba(232, 128, 224, 1);
        break;
    case UI_B_LEFT | UI_B_RIGHT:
        *sym = "\xE2\x97\x80\xE2\x96\xB6";   // ◀▶
        *c = ui_rgba(150, 156, 180, 1);
        break;
    case UI_B_UP | UI_B_DOWN:
        *sym = "\xE2\x86\x95";   // ↕
        *c = ui_rgba(150, 156, 180, 1);
        break;
    case UI_B_TOUCHPAD:
        *sym = "\xE2\x96\xAD";   // ▭
        *c = ui_rgba(150, 156, 180, 1);
        break;
    default:
        *sym = "?";
        *c = UI_DIM;
    }
}

float ui_hint_width(unsigned button, const char *label)
{
    const char *sym;
    UiColor c;
    button_style(button, &sym, &c);
    float disc = (button == (UI_B_LEFT | UI_B_RIGHT)) ? 58 : 36;
    return disc + 12 + ui_text_width(label, 24, 600);
}

float ui_hint(float x, float y, unsigned button, const char *label)
{
    const char *sym;
    UiColor c;
    button_style(button, &sym, &c);
    int wide = button == (UI_B_LEFT | UI_B_RIGHT);
    float dw = wide ? 58 : 36;
    UiColor bg = c;
    bg.a = 0.20f;
    ui_rect(x, y - 27, dw, 36, 18, bg, bg);
    UiColor ring = c;
    ring.a = 0.85f;
    ui_border(x, y - 27, dw, 36, 18, 2, ring);
    ui_text(sym, x + dw / 2, y - 1, wide ? 15 : 22, 700, c, UI_CENTER, 0);
    ui_text(label, x + dw + 12, y, 24, 600, UI_DIM, UI_LEFT, 0);
    return dw + 12 + ui_text_width(label, 24, 600);
}

void ui_ago(long long t, char *out, int sz)
{
    if (t <= 0) {
        snprintf(out, (size_t)sz, "Never played");
        return;
    }
    long long d = (long long)time(NULL) - t;
    if (d < 0)
        d = 0;
    if (d < 60)
        snprintf(out, (size_t)sz, "Played just now");
    else if (d < 3600)
        snprintf(out, (size_t)sz, "Played %lld minute%s ago", d / 60, d / 60 == 1 ? "" : "s");
    else if (d < 86400)
        snprintf(out, (size_t)sz, "Played %lld hour%s ago", d / 3600, d / 3600 == 1 ? "" : "s");
    else if (d < 86400 * 60)
        snprintf(out, (size_t)sz, "Played %lld day%s ago", d / 86400, d / 86400 == 1 ? "" : "s");
    else
        snprintf(out, (size_t)sz, "Played %lld months ago", d / (86400 * 30));
}
