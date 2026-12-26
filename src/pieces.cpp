#include <Arduino.h>
#include "pieces.h"
#include "config.h"
#include "theme.h"
#include "piece_bmp.h"

uint16_t g_aiPieceColor     = 0xBDF7;
bool     g_useCustomAiColor = false;

static const uint16_t* getBmp(int8_t pt) {
    switch (pt) {
        case KING:   return b_king;
        case QUEEN:  return b_queen;
        case ROOK:   return b_rook;
        case BISHOP: return b_bishop;
        case KNIGHT: return b_knight;
        case PAWN:   return b_pawn;
        default:     return nullptr;
    }
}

// Render 30x30 bitmap with two native tones:
//   0x0000 -> fillCol (body)
//   0xce38 -> outCol  (outline + interior details: eye, mane, crown, cross)
//   0xffff -> transparent
// Two-pass ensures outline/details are never lost during downscale.
static void drawFromBmp2Tone(TFT_eSPI &tft, int cx, int cy, int size,
                             uint16_t fillCol, uint16_t outCol, const uint16_t *bmp) {
    if (!bmp) return;
    float scale = (float)size / 30.0f;
    int sw = (int)(30.0f * scale);
    int x0 = cx - sw / 2;
    int y0 = cy - size / 2;

    // Pass 1: interior body fill (0x0000)
    for (int row = 0; row < 30; row++) {
        int sy = y0 + (int)(row * scale);
        int ph = (int)((row + 1) * scale) - (int)(row * scale);
        if (ph < 1) ph = 1;
        for (int col = 0; col < 30; col++) {
            if (bmp[row * 30 + col] != 0x0000) continue;
            int sx = x0 + (int)(col * scale);
            int pw = (int)((col + 1) * scale) - (int)(col * scale);
            if (pw < 1) pw = 1;
            tft.fillRect(sx, sy, pw, ph, fillCol);
        }
    }
    // Pass 2: crisp outline & interior details (0xce38) on top
    for (int row = 0; row < 30; row++) {
        int sy = y0 + (int)(row * scale);
        int ph = (int)((row + 1) * scale) - (int)(row * scale);
        if (ph < 1) ph = 1;
        for (int col = 0; col < 30; col++) {
            if (bmp[row * 30 + col] != 0xce38) continue;
            int sx = x0 + (int)(col * scale);
            int pw = (int)((col + 1) * scale) - (int)(col * scale);
            if (pw < 1) pw = 1;
            tft.fillRect(sx, sy, pw, ph, outCol);
        }
    }
}

// Legacy neon outline style (used only in Cyber preset)
static void drawFromBmpSolid(TFT_eSPI &tft, int cx, int cy, int size, uint16_t color, const uint16_t *bmp) {
    if (!bmp) return;
    float scale = (float)size / 30.0f;
    int sw = (int)(30.0f * scale);
    int x0 = cx - sw / 2;
    int y0 = cy - size / 2;
    for (int row = 0; row < 30; row++) {
        int sy = y0 + (int)(row * scale);
        int ph = (int)((row + 1) * scale) - (int)(row * scale);
        if (ph < 1) ph = 1;
        for (int col = 0; col < 30; col++) {
            if (bmp[row * 30 + col] == 0xffff) continue;
            int sx = x0 + (int)(col * scale);
            int pw = (int)((col + 1) * scale) - (int)(col * scale);
            if (pw < 1) pw = 1;
            tft.fillRect(sx, sy, pw, ph, color);
        }
    }
}

void drawPiece(TFT_eSPI &tft, int cx, int cy, int8_t piece, int size) {
    if (piece == 0) return;
    const uint16_t *bmp = getBmp(Board::pieceType(piece));
    bool isW = Board::isWhite(piece);

    uint16_t bOut = g_useCustomAiColor ? g_aiPieceColor : g_theme->blackOut;

    if (g_theme->outlineOnly) {
        uint16_t outCol = isW ? g_theme->whiteOut : bOut;
        int inner = (size > 14) ? (size - 5) : (size - 3);
        if (inner < 6) inner = 6;
        drawFromBmpSolid(tft, cx, cy, size, outCol, bmp);
        drawFromBmpSolid(tft, cx, cy, inner, 0x0000, bmp);
        return;
    }

    uint16_t fillCol = isW ? g_theme->whiteFill : g_theme->blackFill;
    uint16_t outCol  = isW ? g_theme->whiteOut  : bOut;
    drawFromBmp2Tone(tft, cx, cy, size, fillCol, outCol, bmp);
}

void drawPieceOutline(TFT_eSPI &tft, int cx, int cy, int8_t piece, int size) {
    drawPiece(tft, cx, cy, piece, size);
}

void drawPieceSmall(TFT_eSPI &tft, int cx, int cy, int8_t piece) {
    drawPiece(tft, cx, cy, piece, 13);
}

void drawLegalDot(TFT_eSPI &tft, int cx, int cy) {
    tft.fillCircle(cx, cy, 4, COL_LEGAL_MOVE);
    tft.drawCircle(cx, cy, 4, g_themeColor);
}

// ── Micro 3x5 font for board coordinates ('a'-'h' and '1'-'8') ───────────
// 5 rows x 3 bits packed top-to-bottom, MSB = left pixel
static const uint16_t MICRO_LETTERS[8] = {
    0b010101111101101, // A
    0b110101110101110, // B
    0b011100100100011, // C
    0b110101101101110, // D
    0b111100110100111, // E
    0b111100110100100, // F
    0b011100101101011, // G
    0b101101111101101, // H
};
static const uint16_t MICRO_DIGITS[8] = {
    0b010110010010111, // 1
    0b110001010100111, // 2
    0b110001010001110, // 3
    0b101101111001001, // 4
    0b111100110001110, // 5
    0b011100111101111, // 6
    0b111001010010010, // 7
    0b111101111101111, // 8
};

void drawMicroCoord(TFT_eSPI &tft, int x, int y, char c, uint16_t color) {
    uint16_t bits = 0;
    if (c >= 'a' && c <= 'h') bits = MICRO_LETTERS[c - 'a'];
    else if (c >= 'A' && c <= 'H') bits = MICRO_LETTERS[c - 'A'];
    else if (c >= '1' && c <= '8') bits = MICRO_DIGITS[c - '1'];
    else return;

    for (int r = 0; r < 5; r++) {
        for (int col = 0; col < 3; col++) {
            int bitIdx = 14 - (r * 3 + col);
            if (bits & (1u << bitIdx)) {
                tft.drawPixel(x + col, y + r, color);
            }
        }
    }
}

// ── Square highlights ────────────────────────────────────────────────────
void drawCornerBracketsAt(TFT_eSPI &tft, int x, int y, uint16_t color, int len, int thick) {
    int r = x + SQ_SIZE - 1;
    int b = y + SQ_SIZE - 1;
    for (int t = 0; t < thick; t++) {
        tft.drawFastHLine(x + t, y + t, len, color);
        tft.drawFastVLine(x + t, y + t, len, color);
        tft.drawFastHLine(r - t - len + 1, y + t, len, color);
        tft.drawFastVLine(r - t, y + t, len, color);
        tft.drawFastHLine(x + t, b - t, len, color);
        tft.drawFastVLine(x + t, b - t - len + 1, len, color);
        tft.drawFastHLine(r - t - len + 1, b - t, len, color);
        tft.drawFastVLine(r - t, b - t - len + 1, len, color);
    }
}

void drawCheckSquareAt(TFT_eSPI &tft, int x, int y) {
    tft.drawRect(x, y, SQ_SIZE, SQ_SIZE, COL_CHECK_SQ);
    tft.drawRect(x + 1, y + 1, SQ_SIZE - 2, SQ_SIZE - 2, COL_CHECK_SQ);
}

void drawSelectedHighlightAt(TFT_eSPI &tft, int x, int y) {
    tft.drawRect(x, y, SQ_SIZE, SQ_SIZE, COL_SELECTED);
    tft.drawRect(x + 1, y + 1, SQ_SIZE - 2, SQ_SIZE - 2, COL_SELECTED);
}

void drawHintHighlightAt(TFT_eSPI &tft, int x, int y) {
    drawCornerBracketsAt(tft, x, y, COL_HINT, 8, 2);
}

// ── Vector UI Icons ──────────────────────────────────────────────────────
void drawPowerIcon(TFT_eSPI &tft, int cx, int cy, uint16_t col) {
    tft.drawCircle(cx, cy, 6, col);
    tft.drawCircle(cx, cy, 5, col);
    // Small gap at top of circle
    tft.fillRect(cx - 2, cy - 7, 5, 4, COL_BG);
    // Vertical stem
    tft.drawFastVLine(cx, cy - 7, 7, col);
    tft.drawFastVLine(cx - 1, cy - 7, 7, col);
}

void drawUndoIcon(TFT_eSPI &tft, int cx, int cy, uint16_t col) {
    // Curved undo arrow: top horizontal bar going left + arrowhead + right curve down
    tft.drawFastHLine(cx - 5, cy - 2, 9, col);
    tft.drawFastHLine(cx - 4, cy - 1, 8, col);
    // Arrowhead pointing left
    tft.drawLine(cx - 6, cy - 2, cx - 2, cy - 6, col);
    tft.drawLine(cx - 5, cy - 2, cx - 2, cy - 5, col);
    tft.drawLine(cx - 6, cy - 2, cx - 2, cy + 2, col);
    tft.drawLine(cx - 5, cy - 2, cx - 2, cy + 1, col);
    // Curved tail going down-right and back left
    tft.drawFastVLine(cx + 4, cy - 1, 5, col);
    tft.drawFastVLine(cx + 5, cy,     4, col);
    tft.drawFastHLine(cx - 1, cy + 4, 6, col);
    tft.drawFastHLine(cx,     cy + 3, 5, col);
}

void drawGearIcon(TFT_eSPI &tft, int cx, int cy, uint16_t col) {
    // 8 teeth around circle
    static const int8_t dx[8] = { 0,  4,  6,  4,  0, -4, -6, -4};
    static const int8_t dy[8] = {-6, -4,  0,  4,  6,  4,  0, -4};
    for (int i = 0; i < 8; i++) {
        tft.fillRect(cx + dx[i] - 1, cy + dy[i] - 1, 2, 2, col);
    }
    tft.drawCircle(cx, cy, 4, col);
    tft.drawCircle(cx, cy, 3, col);
    tft.drawPixel(cx, cy, col);
}

void drawHintIcon(TFT_eSPI &tft, int cx, int cy, uint16_t col) {
    // Lightbulb icon
    tft.drawCircle(cx, cy - 2, 4, col);
    tft.drawFastHLine(cx - 2, cy + 3, 5, col);
    tft.drawFastHLine(cx - 1, cy + 5, 3, col);
    tft.drawPixel(cx, cy - 2, col);
}

void drawLevelBars(TFT_eSPI &tft, int cx, int cy, int level, uint16_t activeCol, uint16_t dimCol) {
    // 3 ascending signal-strength bars centered at (cx, cy)
    int x0 = cx - 7;
    int base = cy + 5;
    int heights[3] = {4, 7, 10};
    for (int i = 0; i < 3; i++) {
        uint16_t c = (i <= level) ? activeCol : dimCol;
        tft.fillRect(x0 + i * 5, base - heights[i], 3, heights[i], c);
    }
}
