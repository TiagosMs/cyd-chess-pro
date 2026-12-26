#include <Arduino.h>
#include <Preferences.h>
#include "theme.h"

const ThemePreset g_themes[THEME_COUNT] = {
    // 0: OBSIDIAN — pure tones of black, ivory white pieces, charcoal+silver black pieces
    {
        "OBSIDIANA",
        0x0000, // bg
        0x18C3, // panelBg
        0x0000, // sqDark (#000000)
        0x2945, // sqLight (#292829 charcoal black)
        0x5DDF, // accent (ice blue)
        0xF7BE, // whiteFill (ivory/silver)
        0x1082, // whiteOut (dark outline)
        0x2104, // blackFill (deep charcoal)
        0xBDF7, // blackOut (crisp silver outline & details)
        0x6B6D, // lastCol
        0xFD20, // selCol (amber)
        0x3649, // legalCol
        0xF986, // capCol (coral red)
        0xF800, // checkCol (red)
        0xFFE0, // hintCol (bright yellow)
        false
    },
    // 1: SLATE — Lichess dark blue-slate
    {
        "ARDOSIA",
        0x0841,
        0x18E4,
        0x2146, // deep slate
        0x4A8C, // medium slate
        0x4E5F, // sky blue
        0xFFFF,
        0x10A3,
        0x10A3,
        0xC638,
        0x7C97,
        0xFFE0,
        0x2E8B,
        0xFA08,
        0xF800,
        0x07FF,
        false
    },
    // 2: EMERALD — dark tournament green
    {
        "ESMERALDA",
        0x0841,
        0x10C2,
        0x1A64, // dark forest green
        0x4B67, // muted sage green
        0x3FE8, // bright emerald
        0xFF9C, // warm ivory
        0x1082,
        0x18C3,
        0xCE79,
        0x9DA6,
        0xFFE0,
        0x3FE8,
        0xF986,
        0xF800,
        0xFFE0,
        false
    },
    // 3: WALNUT — dark wood luxury
    {
        "MADEIRA",
        0x1040,
        0x20C1,
        0x3142, // dark walnut
        0x6285, // warm oak
        0xFD20, // gold amber
        0xFF9A, // warm cream
        0x20A0,
        0x1881,
        0xDEBA,
        0xCE08,
        0xFFE0,
        0x5EC9,
        0xF986,
        0xF800,
        0x07FF,
        false
    },
    // 4: CYBER — original neon outline style
    {
        "CYBER",
        0x0000,
        0x1082,
        0x0000,
        0x18C3,
        0x07FF, // neon cyan
        0x0000,
        0x07FF,
        0x0000,
        0xF81F, // neon magenta
        0x7E8C,
        0xFD20,
        0x2C44,
        0xF800,
        0xF800,
        0xFFE0,
        true
    },
};

const ThemePreset *g_theme      = &g_themes[0];
int                g_themeIdx   = 0;
uint16_t           g_themeColor = 0x5DDF;

static void applyThemePtr() {
    if (g_themeIdx < 0 || g_themeIdx >= THEME_COUNT) g_themeIdx = 0;
    g_theme = &g_themes[g_themeIdx];
    g_themeColor = g_theme->accent;
}

void themeInit() {
    Preferences p;
    p.begin("cyd-chess", true);
    g_themeIdx = p.getInt("theme_p", 0);
    p.end();
    applyThemePtr();
}

void themeNext() {
    g_themeIdx = (g_themeIdx + 1) % THEME_COUNT;
    applyThemePtr();
    Preferences p;
    p.begin("cyd-chess", false);
    p.putInt("theme_p", g_themeIdx);
    p.end();
}

void themeSet(int idx) {
    if (idx < 0 || idx >= THEME_COUNT) idx = 0;
    g_themeIdx = idx;
    applyThemePtr();
    Preferences p;
    p.begin("cyd-chess", false);
    p.putInt("theme_p", g_themeIdx);
    p.end();
}
