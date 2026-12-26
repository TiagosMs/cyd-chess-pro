#pragma once

// ── Hardware version ──────────────────────────────────────────────────────
#ifndef CYD_USB_VERSION
#define CYD_USB_VERSION  1
#endif

// ── Display (ILI9341 / ST7789 on HSPI) ───────────────────────────────────
#define TFT_MOSI   13
#define TFT_MISO   12
#define TFT_SCLK   14
#define TFT_CS     15
#define TFT_DC      2
#define TFT_RST    -1
#define TFT_BL     21

// ── Touch (XPT2046 on VSPI) ───────────────────────────────────────────────
#define TOUCH_CS   33
#define TOUCH_IRQ  36
#define TOUCH_MOSI 32
#define TOUCH_MISO 39
#define TOUCH_SCLK 25
#define TOUCH_X_MIN  300
#define TOUCH_X_MAX 3900
#define TOUCH_Y_MIN  200
#define TOUCH_Y_MAX 3800

// ── CYD Onboard RGB LED (active-LOW) & Speaker/Buzzer (P3) ───────────────
#define LED_R_PIN   4
#define LED_G_PIN  16
#define LED_B_PIN  17
#define AUDIO_PIN  26

// ── Screen (320x240 landscape) ───────────────────────────────────────────
#define SCREEN_W   320
#define SCREEN_H   240

// ── Layout geometry (38 + 1 + 5 + 1 + 2 + 232 + 2 + 1 + 38 = 320px) ─────
#define SQ_SIZE      29
#define BOARD_W      (8 * SQ_SIZE)   // 232
#define BOARD_H      (8 * SQ_SIZE)   // 232
#define BOARD_X      47
#define BOARD_Y      4
#define BOARD_BORDER 2

// Eval bar (5px vertical bar just left of board border)
#define EVAL_X       39
#define EVAL_Y       BOARD_Y
#define EVAL_W       5
#define EVAL_H       BOARD_H

// Square center coordinates (sf = screen file 0..7, sr = screen rank 0..7 top-down)
#define SQ_CX(sf)    (BOARD_X + (sf) * SQ_SIZE + SQ_SIZE / 2)
#define SQ_CY(sr)    (BOARD_Y + (sr) * SQ_SIZE + SQ_SIZE / 2)

// Pixel to screen square
#define PX_TO_FILE(px)  (((px) - BOARD_X) / SQ_SIZE)
#define PX_TO_RANK(py)  (((py) - BOARD_Y) / SQ_SIZE)

// ── Left panel (clocks, captured pieces, material adv, last SAN) ─────────
#define LPANEL_X     0
#define LPANEL_W     38
#define LPANEL_CX    19

// ── Right panel (icons, status, HINT, LVL, NEW, CFG, THEME) ─────────────
#define RPANEL_X     282
#define RPANEL_W     38
#define RPANEL_CX    301

// Right-panel top icons
#define PWR_BTN_X    RPANEL_CX
#define PWR_BTN_Y    14
#define PWR_BTN_R    7

#define UNDO_BTN_X   RPANEL_CX
#define UNDO_BTN_Y   37
#define UNDO_BTN_R   7

// Status area (double-buffered sprite: RPANEL_W x 30)
#define STATUS_Y     50
#define STATUS_H     30

// Right-panel tactile buttons
#define BTN_W        36
#define BTN_H        21
#define BTN_X        283

#define HINT_BTN_Y   84
#define LVL_BTN_Y    110
#define NEW_BTN_Y    136
#define CFG_BTN_Y    162
#define THEME_BTN_Y  194

// Bottom-right theme pill/circle (short tap = next theme, long press = touch rot)
#define THEME_ICON_X RPANEL_CX
#define THEME_ICON_Y 224
#define THEME_ICON_R 8

// ── Fixed utility colors (RGB565) ────────────────────────────────────────
#define COL_BLACK       0x0000
#define COL_WHITE       0xFFFF
#define COL_RED         0xF800
#define COL_GREEN       0x07E0
#define COL_EMERALD     0x26C9
#define COL_GOLD        0xFDA0
#define COL_LIGHT_GRAY  0xC618
#define COL_MID_GRAY    0x8410
#define COL_DIM_GRAY    0x4208
#define COL_AMBER       0xFD20
#define COL_CYAN        0x07FF

// Dynamic theme color macros (defined in theme.h)
#define COL_BG          (g_theme->bg)
#define COL_PANEL       (g_theme->panelBg)
#define COL_DARK_SQ     (g_theme->sqDark)
#define COL_LIGHT_SQ    (g_theme->sqLight)
#define COL_SELECTED    (g_theme->selCol)
#define COL_LEGAL_MOVE  (g_theme->legalCol)
#define COL_LAST_MOVE   (g_theme->lastCol)
#define COL_CAPTURE     (g_theme->capCol)
#define COL_CHECK_SQ    (g_theme->checkCol)
#define COL_HINT        (g_theme->hintCol)

// ── Timings ──────────────────────────────────────────────────────────────
#define AI_THINK_DELAY   140
#define AUTODIM_MS       120000UL   // 2 minutes idle -> smooth dim
#define BL_BRIGHT_FULL   255
#define BL_BRIGHT_DIM    32
