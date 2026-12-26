#pragma once
#include <cstdint>

struct ThemePreset {
    const char *name;
    uint16_t bg;
    uint16_t panelBg;
    uint16_t sqDark;
    uint16_t sqLight;
    uint16_t accent;
    uint16_t whiteFill;
    uint16_t whiteOut;
    uint16_t blackFill;
    uint16_t blackOut;
    uint16_t lastCol;
    uint16_t selCol;
    uint16_t legalCol;
    uint16_t capCol;
    uint16_t checkCol;
    uint16_t hintCol;
    bool     outlineOnly; // true for Cyber neon look
};

#define THEME_COUNT 5

extern const ThemePreset  g_themes[THEME_COUNT];
extern const ThemePreset *g_theme;
extern int                g_themeIdx;
extern uint16_t           g_themeColor; // alias of g_theme->accent

void themeInit();
void themeNext();
void themeSet(int idx);
