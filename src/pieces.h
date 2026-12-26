#pragma once
#include <TFT_eSPI.h>
#include "board.h"

extern uint16_t g_aiPieceColor;       // optional custom black-piece outline/accent
extern bool     g_useCustomAiColor;   // false = use active theme's blackOut

// Draw a 2-tone chess piece centered at (cx, cy) scaled to `size` pixels.
void drawPiece(TFT_eSPI &tft, int cx, int cy, int8_t piece, int size = 24);

// Draw large piece for splash screen.
void drawPieceOutline(TFT_eSPI &tft, int cx, int cy, int8_t piece, int size = 40);

// Draw small captured piece icon.
void drawPieceSmall(TFT_eSPI &tft, int cx, int cy, int8_t piece);

// Draw legal move indicator dot (empty target square).
void drawLegalDot(TFT_eSPI &tft, int cx, int cy);

// Draw 3x5 micro algebraic coordinate ('a'-'h' or '1'-'8') at pixel (x, y).
void drawMicroCoord(TFT_eSPI &tft, int x, int y, char c, uint16_t color);

// Pixel-coordinate square overlays (work on TFT and offscreen TFT_eSprite).
void drawCornerBracketsAt(TFT_eSPI &tft, int x, int y, uint16_t color, int len = 5, int thick = 1);
void drawCheckSquareAt(TFT_eSPI &tft, int x, int y);
void drawSelectedHighlightAt(TFT_eSPI &tft, int x, int y);
void drawHintHighlightAt(TFT_eSPI &tft, int x, int y);

// Vector UI icons
void drawPowerIcon(TFT_eSPI &tft, int cx, int cy, uint16_t col);
void drawUndoIcon(TFT_eSPI &tft, int cx, int cy, uint16_t col);
void drawGearIcon(TFT_eSPI &tft, int cx, int cy, uint16_t col);
void drawHintIcon(TFT_eSPI &tft, int cx, int cy, uint16_t col);
void drawLevelBars(TFT_eSPI &tft, int cx, int cy, int level, uint16_t activeCol, uint16_t dimCol);
