/**
 * CYD-Chess Pro — Cyberpunk/Classic Chess for ESP32 CYD (320x240 ST7789)
 * Features:
 *  - 2-tone solid piece artwork (5 curated themes: Obsidian/Slate/Emerald/Walnut/Cyber)
 *  - Zero-flicker sprite rendering & smooth ease-out piece slide animation
 *  - Live Eval Bar, micro algebraic coordinates (a-h/1-8), material advantage (+N), SAN last move
 *  - 3 AI levels (Easy/Med/Hard+Quiescence), 22-line Opening Book, animated thinking dots
 *  - Tactical HINT button, optional Blitz/Rapid chess clock (3/5/10 min)
 *  - Complete FIDE draw rules (stalemate, 50-move, insufficient material, 3-fold repetition)
 *  - Pawn promotion 2x2 popup, End-of-Game modal (Rematch / View Board), 2-tap NEW confirm
 *  - Vector UI icons with tactile press feedback, onboard RGB LED, PWM buzzer SFX, auto-dim backlight
 */

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <math.h>
#include <string.h>

static TFT_eSPI     tft;
static TFT_eSPI    *disp = &tft;
#include <XPT2046_Touchscreen.h>
#include <Preferences.h>
#include "config.h"
#include "theme.h"
#include "pieces.h"
#include "board.h"
#include "engine.h"

static SPIClass    touchSPI(VSPI);
static XPT2046_Touchscreen ts(TOUCH_CS);

// ── Pre-allocated offscreen sprites (zero heap churn, zero flicker) ──────
static const int      ANIM_PIECE_SZ = 26;
static const int      ANIM_HALF     = ANIM_PIECE_SZ / 2;
static const int      ANIM_BUF_SZ   = 56;
static const uint16_t TRANSP_COL    = 0x0001;

static TFT_eSprite s_sqSpr(&tft);      // 29x29 single square buffer
static TFT_eSprite s_infoSpr(&tft);    // 38x30 right status buffer
static TFT_eSprite s_pieceSpr(&tft);   // 26x26 sliding piece cache
static TFT_eSprite s_animSpr(&tft);    // 56x56 animation compositor
static TFT_eSprite s_evalSpr(&tft);    // 5x232 eval bar buffer
static TFT_eSprite s_clkSpr(&tft);     // 38x16 clock pill buffer

// ── Touch state ──────────────────────────────────────────────────────────
static int16_t  tx = 0, ty = 0;
static int      g_lastTouchSq = -1;
static bool     g_touchActive = false;
static int      g_touchEvent = 0;
static bool     g_touchDownEdge = false;
static int      g_touchEventSq = -1;

// ── Game state ───────────────────────────────────────────────────────────
static Board    g_board;
static int8_t   g_selected = -1;
static Move     g_legalMoves[256];
static int      g_numLegal = 0;
static bool     g_gameOver = false;
static int      g_gameResult = RESULT_NONE;
static int      g_endReason = END_NONE;
static int8_t   g_playerSide = 1;       // 1 = White, -1 = Black (in VS AI)
static bool     g_twoPlayer  = false;
static int      g_difficulty = DIFF_MED;
static Move     g_lastMove;
static bool     g_hasLastMove = false;
static char     g_lastSAN[10] = "";
static int      g_checkKingSq = -1;
static bool     g_aiPending = false;
static unsigned long g_aiPendingTime = 0;
static bool     g_aiThinking = false;
static int      g_thinkTick = 0;

// Hint highlight squares
static int      g_hintFrom = -1;
static int      g_hintTo   = -1;

// Eval bar smoothed ratio (0.0 = Black winning, 1.0 = White winning)
static float    g_evalRatio = 0.5f;

// Position hash history for 3-fold repetition
#define MAX_HASH_HISTORY 256
static uint32_t g_posHashes[MAX_HASH_HISTORY];
static int      g_posHashCount = 0;

// Undo history
#define MAX_HISTORY 24
struct UndoSnap {
    BoardState board;
    int32_t    whiteMs;
    int32_t    blackMs;
    int        hashCount;
};
static UndoSnap g_history[MAX_HISTORY];
static int      g_historyCount = 0;

// ── Chess clock (0=OFF, 1=3m, 2=5m, 3=10m) ──────────────────────────────
static int           g_clockMode = 0;
static const int32_t CLOCK_INIT_MS[4] = {0, 180000, 300000, 600000};
static int32_t       g_whiteTimeMs = 0;
static int32_t       g_blackTimeMs = 0;
static unsigned long g_lastClockTick = 0;
static int32_t       g_lastDispW = -1;
static int32_t       g_lastDispB = -1;

// ── UI overlays & confirmation states ────────────────────────────────────
static bool     g_inConfig = false;
static bool     g_promoPending = false;
static int      g_promoFrom = -1;
static int      g_promoTo   = -1;
static int8_t   g_promoSide = 1;
static bool     g_endModal = false;
static unsigned long g_newConfirmUntil = 0;

// ── Hardware feedback: CYD RGB LED, Buzzer SFX, PWM Backlight Auto-Dim ──
static bool          g_ledEnabled = true;
static bool          g_sfxEnabled = true;
static bool          g_autoDim    = true;
static bool          g_isDimmed   = false;
static uint8_t       g_blLevel    = BL_BRIGHT_FULL;
static unsigned long g_lastInputMs = 0;

static const int LED_CH_R = 0;
static const int LED_CH_G = 1;
static const int LED_CH_B = 2;
static const int SFX_CH   = 3;
static const int BL_CH    = 4;

// Custom black-piece outline palette (index 0 = AUTO from theme)
static const uint16_t AI_COLORS[] = {0x0000, 0xF98C, 0xF81F, 0xFD20, 0xFFE0, 0x07E0, 0x07FF};
static const int AI_COLOR_COUNT = 7;
static int g_aiColorIdx = 0; // 0 = AUTO (theme default)

// ── Forward declarations ─────────────────────────────────────────────────
static void redrawAll();
static void drawBoard();
static void drawNewButton(bool pressed = false);
static void drawLvlButton(bool pressed = false);
static void drawHintButton(bool pressed = false);
static void drawCfgButton(bool pressed = false);
static void drawRightInfo();
static void drawUndoButton();
static void drawCaptured();
static void drawLastSAN();
static void drawClocks(bool force = false);
static void drawEvalBar(bool animate = false);
static void drawConfigMenu();
static void drawPromoPopup();
static void drawEndModal();
static void ledUpdateState();
static void clearHint();

// ── Coordinate helpers (handles Play-as-Black board flip) ────────────────
static inline bool isBoardFlipped() {
    return !g_twoPlayer && (g_playerSide < 0);
}
static inline int b2sFile(int f) { return isBoardFlipped() ? (7 - f) : f; }
static inline int b2sRank(int r) { return isBoardFlipped() ? r : (7 - r); }
static inline int s2bFile(int sf) { return isBoardFlipped() ? (7 - sf) : sf; }
static inline int s2bRank(int sr) { return isBoardFlipped() ? sr : (7 - sr); }

// ── Sprite initialization ────────────────────────────────────────────────
static void initSprites() {
    s_sqSpr.setColorDepth(16);    s_sqSpr.createSprite(SQ_SIZE, SQ_SIZE);
    s_infoSpr.setColorDepth(16);  s_infoSpr.createSprite(RPANEL_W, STATUS_H);
    s_pieceSpr.setColorDepth(16); s_pieceSpr.createSprite(ANIM_PIECE_SZ, ANIM_PIECE_SZ);
    s_animSpr.setColorDepth(16);  s_animSpr.createSprite(ANIM_BUF_SZ, ANIM_BUF_SZ);
    s_evalSpr.setColorDepth(16);  s_evalSpr.createSprite(EVAL_W, EVAL_H);
    s_clkSpr.setColorDepth(16);   s_clkSpr.createSprite(LPANEL_W, 16);
}

// ── NVS helpers ──────────────────────────────────────────────────────────
static int32_t nvsGetInt(const char *key, int32_t def) {
    Preferences p; p.begin("cyd-chess", true);
    int32_t v = p.getInt(key, def); p.end();
    return v;
}
static void nvsPutInt(const char *key, int32_t val) {
    Preferences p; p.begin("cyd-chess", false);
    p.putInt(key, val); p.end();
}

static void applyAiColorChoice() {
    if (g_aiColorIdx <= 0 || g_aiColorIdx >= AI_COLOR_COUNT) {
        g_aiColorIdx = 0;
        g_useCustomAiColor = false;
        g_aiPieceColor = g_theme->blackOut;
    } else {
        g_useCustomAiColor = true;
        g_aiPieceColor = AI_COLORS[g_aiColorIdx];
    }
}

static void loadSettings() {
    Preferences p; p.begin("cyd-chess", true);
    g_difficulty = p.getInt("diff", DIFF_MED);
    if (g_difficulty < DIFF_EASY || g_difficulty > DIFF_HARD) g_difficulty = DIFF_MED;
    g_twoPlayer  = p.getInt("two_p", 0) != 0;
    g_playerSide = (p.getInt("p_side", 1) < 0) ? -1 : 1;
    g_clockMode  = p.getInt("clk_m", 0);
    if (g_clockMode < 0 || g_clockMode > 3) g_clockMode = 0;
    g_aiColorIdx = p.getInt("ai_col2", 0);
    g_ledEnabled = p.getInt("led_en", 1) != 0;
    g_sfxEnabled = p.getInt("sfx_en", 1) != 0;
    g_autoDim    = p.getInt("dim_en", 1) != 0;
    p.end();
    applyAiColorChoice();
    engineSetDifficulty(g_difficulty);
}

static void saveSettings() {
    Preferences p; p.begin("cyd-chess", false);
    p.putInt("diff", g_difficulty);
    p.putInt("two_p", g_twoPlayer ? 1 : 0);
    p.putInt("p_side", g_playerSide);
    p.putInt("clk_m", g_clockMode);
    p.putInt("ai_col2", g_aiColorIdx);
    p.putInt("led_en", g_ledEnabled ? 1 : 0);
    p.putInt("sfx_en", g_sfxEnabled ? 1 : 0);
    p.putInt("dim_en", g_autoDim ? 1 : 0);
    p.end();
}

static void saveGame() {
    Preferences p; p.begin("cyd-chess", false);
    p.putBytes("board", g_board.state.squares, 64);
    p.putInt("side", g_board.state.sideToMove);
    p.putInt("castle", g_board.state.castling);
    p.putInt("ep", g_board.state.epSquare);
    p.putInt("hmclock", g_board.state.halfMoveClock);
    p.putInt("fmnum", g_board.state.fullMoveNumber);
    p.putInt("gameover", g_gameOver ? 1 : 0);
    p.putInt("result", g_gameResult);
    p.putInt("endrsn", g_endReason);
    p.putInt("w_ms", g_whiteTimeMs);
    p.putInt("b_ms", g_blackTimeMs);
    p.end();
}

static bool loadGame() {
    Preferences p; p.begin("cyd-chess", true);
    size_t len = p.getBytesLength("board");
    if (len != 64) { p.end(); return false; }
    p.getBytes("board", g_board.state.squares, 64);
    g_board.state.sideToMove = (int8_t)p.getInt("side", 1);
    g_board.state.castling = (uint8_t)p.getInt("castle", 0xF);
    g_board.state.epSquare = (int8_t)p.getInt("ep", -1);
    g_board.state.halfMoveClock = (uint8_t)p.getInt("hmclock", 0);
    g_board.state.fullMoveNumber = (uint8_t)p.getInt("fmnum", 1);
    g_gameOver = p.getInt("gameover", 0) != 0;
    g_gameResult = p.getInt("result", 0);
    g_endReason = p.getInt("endrsn", 0);
    g_whiteTimeMs = p.getInt("w_ms", CLOCK_INIT_MS[g_clockMode]);
    g_blackTimeMs = p.getInt("b_ms", CLOCK_INIT_MS[g_clockMode]);
    p.end();
    bool wK=false, bK=false;
    for (int i=0;i<64;i++) {
        if (g_board.state.squares[i]==KING) wK=true;
        if (g_board.state.squares[i]==-KING) bK=true;
    }
    if (!wK||!bK) { g_board.setStartPos(); g_gameOver=false; return false; }
    return true;
}

static void clearSavedGame() {
    Preferences p; p.begin("cyd-chess", false);
    p.remove("board"); p.remove("side"); p.remove("castle");
    p.remove("ep"); p.remove("hmclock"); p.remove("fmnum");
    p.remove("gameover"); p.remove("result"); p.remove("endrsn");
    p.remove("w_ms"); p.remove("b_ms");
    p.end();
}

// ── Backlight PWM & Auto-Dim (GPIO 21) ───────────────────────────────────
static void blInit() {
    ledcSetup(BL_CH, 5000, 8);
    ledcAttachPin(TFT_BL, BL_CH);
    g_blLevel = BL_BRIGHT_FULL;
    ledcWrite(BL_CH, g_blLevel);
    g_isDimmed = false;
    g_lastInputMs = millis();
}

static void blFadeTo(uint8_t target) {
    int cur = g_blLevel;
    int step = (target > cur) ? 14 : -10;
    while (cur != target) {
        cur += step;
        if ((step > 0 && cur > target) || (step < 0 && cur < target)) cur = target;
        ledcWrite(BL_CH, (uint8_t)cur);
        delay(8);
    }
    g_blLevel = target;
}

static void blTouchWake() {
    g_lastInputMs = millis();
    if (g_isDimmed) {
        g_isDimmed = false;
        blFadeTo(BL_BRIGHT_FULL);
    }
}

static void blCheckAutoDim() {
    if (!g_autoDim || g_isDimmed || g_aiThinking || g_aiPending) return;
    if (millis() - g_lastInputMs >= AUTODIM_MS) {
        g_isDimmed = true;
        blFadeTo(BL_BRIGHT_DIM);
    }
}

// ── CYD Onboard RGB LED (active-LOW, subtle PWM) ─────────────────────────
static void ledInit() {
    ledcSetup(LED_CH_R, 5000, 8); ledcAttachPin(LED_R_PIN, LED_CH_R);
    ledcSetup(LED_CH_G, 5000, 8); ledcAttachPin(LED_G_PIN, LED_CH_G);
    ledcSetup(LED_CH_B, 5000, 8); ledcAttachPin(LED_B_PIN, LED_CH_B);
    ledcWrite(LED_CH_R, 255);
    ledcWrite(LED_CH_G, 255);
    ledcWrite(LED_CH_B, 255);
}

static void ledSet(uint8_t r, uint8_t g, uint8_t b) {
    if (!g_ledEnabled) { r = g = b = 0; }
    ledcWrite(LED_CH_R, 255 - r);
    ledcWrite(LED_CH_G, 255 - g);
    ledcWrite(LED_CH_B, 255 - b);
}

static void ledOff() {
    ledcWrite(LED_CH_R, 255);
    ledcWrite(LED_CH_G, 255);
    ledcWrite(LED_CH_B, 255);
}

static void ledUpdateState() {
    if (!g_ledEnabled) { ledOff(); return; }
    if (g_gameOver) {
        ledSet(22, 12, 0);
    } else if (g_aiThinking || g_aiPending) {
        ledSet(0, 8, 28);
    } else if (g_checkKingSq >= 0) {
        ledSet(28, 0, 0);
    } else if (g_twoPlayer) {
        if (g_board.state.sideToMove > 0) ledSet(0, 16, 4);
        else                              ledSet(14, 0, 22);
    } else if (g_board.state.sideToMove == g_playerSide) {
        ledSet(0, 16, 4);
    } else {
        ledSet(0, 8, 28);
    }
}

// ── Optional PWM Speaker/Buzzer SFX (GPIO 26 / P3) ───────────────────────
static void sfxInit() {
    ledcSetup(SFX_CH, 2000, 8);
    ledcAttachPin(AUDIO_PIN, SFX_CH);
    ledcWriteTone(SFX_CH, 0);
}

static void sfxTone(uint32_t freq, uint16_t ms) {
    if (!g_sfxEnabled) return;
    ledcWriteTone(SFX_CH, freq);
    delay(ms);
    ledcWriteTone(SFX_CH, 0);
}

static void sfxSelect()   { sfxTone(880, 12); }
static void sfxMove()     { sfxTone(520, 18); }
static void sfxCapture()  { sfxTone(660, 20); delay(10); sfxTone(440, 26); }
static void sfxCheck()    { sfxTone(980, 28); delay(15); sfxTone(1240, 38); }
static void sfxHint()     { sfxTone(740, 16); delay(10); sfxTone(1046, 22); }
static void sfxGameOver() { sfxTone(523, 40); delay(18); sfxTone(659, 40); delay(18); sfxTone(784, 65); }

// ── Touch ────────────────────────────────────────────────────────────────
static int s_touchRotation = 2;
static bool rawToScreen(int16_t *sx, int16_t *sy) {
    if (!ts.touched()) return false;
    TS_Point pt = ts.getPoint();
    *sx = map(pt.y, TOUCH_Y_MIN, TOUCH_Y_MAX, 0, SCREEN_W-1);
    *sy = map(pt.x, TOUCH_X_MIN, TOUCH_X_MAX, SCREEN_H-1, 0);
#if CYD_USB_VERSION == 2
    *sx = SCREEN_W-1-*sx; *sy = SCREEN_H-1-*sy;
#endif
    *sx = constrain(*sx,0,SCREEN_W-1); *sy = constrain(*sy,0,SCREEN_H-1);
    return true;
}

static void pollTouch() {
    g_touchEvent = 0;
    g_touchDownEdge = false;
    int16_t rx, ry;
    if (!rawToScreen(&rx, &ry)) {
        g_lastTouchSq = -1;
        g_touchActive = false;
        return;
    }

    // If screen was auto-dimmed, wake smoothly and consume this tap!
    if (g_isDimmed) {
        blTouchWake();
        while (rawToScreen(&rx, &ry)) delay(20);
        g_touchActive = false;
        g_lastTouchSq = -1;
        return;
    }
    g_lastInputMs = millis();

    tx = rx; ty = ry;

    int sq = -1;
    if (tx>=BOARD_X && tx<BOARD_X+BOARD_W && ty>=BOARD_Y && ty<BOARD_Y+BOARD_H) {
        int sf=PX_TO_FILE(tx), sr=PX_TO_RANK(ty);
        if (sf>=0&&sf<8&&sr>=0&&sr<8) sq = SQ(s2bFile(sf), s2bRank(sr));
    }

    if (!g_touchActive) {
        g_touchActive = true;
        g_touchDownEdge = true;
        g_lastTouchSq = sq;
        g_touchEvent = 1;
        g_touchEventSq = sq;
    } else if (sq != g_lastTouchSq) {
        g_lastTouchSq = sq;
        g_touchEvent = 1;
        g_touchEventSq = sq;
    }
}

static bool touchIsHeld(int16_t *ox=nullptr, int16_t *oy=nullptr) {
    int16_t rx,ry; bool t=rawToScreen(&rx,&ry);
    if (t) { if(ox)*ox=rx; if(oy)*oy=ry; }
    return t;
}
static void touchSetRotation(int r) { s_touchRotation=r&3; nvsPutInt("touch_rot",s_touchRotation); ts.setRotation(s_touchRotation); }
static int touchGetRotation() { return s_touchRotation; }

// ── Repetition & check tracking ──────────────────────────────────────────
static void recordCurrentHash() {
    if (g_posHashCount < MAX_HASH_HISTORY) {
        g_posHashes[g_posHashCount++] = g_board.positionHash();
    }
}

static bool isThreefoldRepetition() {
    if (g_posHashCount < 5) return false;
    uint32_t cur = g_board.positionHash();
    int count = 0;
    for (int i = 0; i < g_posHashCount; i++) {
        if (g_posHashes[i] == cur) count++;
    }
    return count >= 3;
}

static void updateCheckKingSq() {
    g_checkKingSq = -1;
    if (!g_board.inCheck()) return;
    int8_t king = (g_board.state.sideToMove > 0) ? KING : -KING;
    for (int sq = 0; sq < 64; sq++) {
        if (g_board.state.squares[sq] == king) { g_checkKingSq = sq; break; }
    }
}

static void evaluateGameEnd() {
    int reason = END_NONE;
    int res = g_board.getResult(&reason);
    if (res == RESULT_NONE && isThreefoldRepetition()) {
        res = RESULT_DRAW;
        reason = END_REPETITION;
    }
    g_gameResult = res;
    g_endReason  = reason;
    g_gameOver   = (res != RESULT_NONE);
}

// ── Zero-flicker offscreen square renderer (with micro-coordinates!) ─────
static void drawSquareAt(TFT_eSPI &target, int sq, int ox, int oy, int hidePieceSq = -1) {
    int f = SQ_FILE(sq), r = SQ_RANK(sq);
    int sf = b2sFile(f), sr = b2sRank(r);
    bool isDark = ((f + (7 - r)) & 1) != 0;
    uint16_t sc = isDark ? COL_DARK_SQ : COL_LIGHT_SQ;
    target.fillRect(ox, oy, SQ_SIZE, SQ_SIZE, sc);

    // Subtle micro algebraic coordinates on edge squares (sf==0 for ranks, sr==7 for files)
    uint16_t coordCol = isDark ? COL_MID_GRAY : COL_DIM_GRAY;
    if (g_themeIdx == 0 && !isDark) coordCol = COL_MID_GRAY; // readable on obsidian charcoal
    if (sf == 0) {
        drawMicroCoord(target, ox + 2, oy + 2, (char)('1' + r), coordCol);
    }
    if (sr == 7) {
        drawMicroCoord(target, ox + SQ_SIZE - 5, oy + SQ_SIZE - 7, (char)('a' + f), coordCol);
    }

    if (g_hasLastMove && (sq == g_lastMove.from || sq == g_lastMove.to)) {
        drawCornerBracketsAt(target, ox, oy, COL_LAST_MOVE, 5, 1);
    }
    if (sq == g_hintFrom || sq == g_hintTo) {
        drawHintHighlightAt(target, ox, oy);
    }
    if (sq == g_checkKingSq) {
        drawCheckSquareAt(target, ox, oy);
    }
    if (sq == g_selected) {
        drawSelectedHighlightAt(target, ox, oy);
    }

    int8_t p = g_board.state.squares[sq];
    if (p != 0 && sq != hidePieceSq) {
        drawPiece(target, ox + SQ_SIZE / 2, oy + SQ_SIZE / 2, p, 24);
    }

    if (g_selected >= 0 && hidePieceSq < 0) {
        for (int i = 0; i < g_numLegal; i++) {
            if (g_legalMoves[i].to == sq) {
                bool isCap = (p != 0) || (g_legalMoves[i].captured != 0);
                if (isCap) drawCornerBracketsAt(target, ox, oy, COL_CAPTURE, 6, 2);
                else       drawLegalDot(target, ox + SQ_SIZE / 2, oy + SQ_SIZE / 2);
                break;
            }
        }
    }
}

static void redrawSquare(int sq, int hidePieceSq = -1) {
    if (sq < 0 || sq >= 64) return;
    int sf = b2sFile(SQ_FILE(sq));
    int sr = b2sRank(SQ_RANK(sq));
    int x = BOARD_X + sf * SQ_SIZE;
    int y = BOARD_Y + sr * SQ_SIZE;

    if (disp == &tft && s_sqSpr.created()) {
        drawSquareAt(s_sqSpr, sq, 0, 0, hidePieceSq);
        s_sqSpr.pushSprite(x, y);
    } else {
        drawSquareAt(*disp, sq, x, y, hidePieceSq);
    }
}

static void clearHint() {
    if (g_hintFrom < 0 && g_hintTo < 0) return;
    int f = g_hintFrom, t = g_hintTo;
    g_hintFrom = -1;
    g_hintTo   = -1;
    if (f >= 0) redrawSquare(f);
    if (t >= 0) redrawSquare(t);
}

// ── Live Eval Bar (5x232px, double-buffered, smoothly animated) ──────────
static float computeTargetEvalRatio() {
    if (g_gameResult == RESULT_WHITE_WIN) return 0.98f;
    if (g_gameResult == RESULT_BLACK_WIN) return 0.02f;
    if (g_gameResult == RESULT_DRAW)      return 0.50f;
    float cp = (float)engineEvaluate(g_board);
    float r = 0.5f + 0.46f * (cp / (fabsf(cp) + 450.0f));
    if (r < 0.04f) r = 0.04f;
    if (r > 0.96f) r = 0.96f;
    return r;
}

static void renderEvalBarRatio(float whiteRatio) {
    int whiteH = (int)lroundf(whiteRatio * (float)EVAL_H);
    if (whiteH < 2) whiteH = 2;
    if (whiteH > EVAL_H - 2) whiteH = EVAL_H - 2;

    uint16_t wCol = g_theme->outlineOnly ? g_theme->accent : g_theme->whiteFill;
    uint16_t bCol = g_theme->outlineOnly ? 0x2104          : 0x2104;

    bool flip = isBoardFlipped();
    auto drawInto = [&](TFT_eSPI &dst, int ox, int oy) {
        if (!flip) {
            // White at bottom, Black at top
            int blackH = EVAL_H - whiteH;
            dst.fillRect(ox, oy, EVAL_W, blackH, bCol);
            dst.fillRect(ox, oy + blackH, EVAL_W, whiteH, wCol);
        } else {
            // White at top, Black at bottom
            dst.fillRect(ox, oy, EVAL_W, whiteH, wCol);
            dst.fillRect(ox, oy + whiteH, EVAL_W, EVAL_H - whiteH, bCol);
        }
        // Subtle 50% equilibrium tick
        dst.drawFastHLine(ox, oy + EVAL_H / 2, EVAL_W, COL_MID_GRAY);
    };

    if (disp == &tft && s_evalSpr.created()) {
        drawInto(s_evalSpr, 0, 0);
        s_evalSpr.pushSprite(EVAL_X, EVAL_Y);
    } else {
        drawInto(*disp, EVAL_X, EVAL_Y);
    }
}

static void drawEvalBar(bool animate) {
    float target = computeTargetEvalRatio();
    if (!animate || fabsf(target - g_evalRatio) < 0.01f) {
        g_evalRatio = target;
        renderEvalBarRatio(g_evalRatio);
        return;
    }
    float start = g_evalRatio;
    const int steps = 6;
    for (int i = 1; i <= steps; i++) {
        float u = (float)i / (float)steps;
        float e = 1.0f - (1.0f - u) * (1.0f - u);
        g_evalRatio = start + (target - start) * e;
        renderEvalBarRatio(g_evalRatio);
        delay(10);
    }
    g_evalRatio = target;
}

// ── Smooth zero-flicker piece slide animation ────────────────────────────
static void animatePieceSlide(int fromSq, int toSq, int8_t piece, int hideSq) {
    if (!s_pieceSpr.created() || !s_animSpr.created() || piece == 0) return;

    int x0 = SQ_CX(b2sFile(SQ_FILE(fromSq)));
    int y0 = SQ_CY(b2sRank(SQ_RANK(fromSq)));
    int x1 = SQ_CX(b2sFile(SQ_FILE(toSq)));
    int y1 = SQ_CY(b2sRank(SQ_RANK(toSq)));

    float dx = (float)(x1 - x0);
    float dy = (float)(y1 - y0);
    float dist = sqrtf(dx * dx + dy * dy);
    if (dist < 1.0f) return;

    s_pieceSpr.fillSprite(TRANSP_COL);
    drawPiece(s_pieceSpr, ANIM_HALF, ANIM_HALF, piece, 24);

    int steps = (int)(dist / 7.5f);
    if (steps < 8)  steps = 8;
    if (steps > 26) steps = 26;
    const uint32_t frameMs = (steps <= 12) ? 13 : 10;

    int prevX = x0, prevY = y0;
    const int bxMax = BOARD_X + BOARD_W - 1;
    const int byMax = BOARD_Y + BOARD_H - 1;

    for (int i = 1; i <= steps; i++) {
        uint32_t tStart = millis();
        float u = (float)i / (float)steps;
        float ease = 1.0f - (1.0f - u) * (1.0f - u);
        int curX = x0 + (int)lroundf(dx * ease);
        int curY = y0 + (int)lroundf(dy * ease);

        int rx0 = min(prevX, curX) - ANIM_HALF;
        int ry0 = min(prevY, curY) - ANIM_HALF;
        int rx1 = max(prevX, curX) + ANIM_HALF;
        int ry1 = max(prevY, curY) + ANIM_HALF;
        if (rx0 < BOARD_X) rx0 = BOARD_X;
        if (ry0 < BOARD_Y) ry0 = BOARD_Y;
        if (rx1 > bxMax)   rx1 = bxMax;
        if (ry1 > byMax)   ry1 = byMax;

        int rw = rx1 - rx0 + 1;
        int rh = ry1 - ry0 + 1;
        if (rw > ANIM_BUF_SZ) rw = ANIM_BUF_SZ;
        if (rh > ANIM_BUF_SZ) rh = ANIM_BUF_SZ;

        int sf0 = max(0, (rx0 - BOARD_X) / SQ_SIZE);
        int sf1 = min(7, (rx0 + rw - 1 - BOARD_X) / SQ_SIZE);
        int sr0 = max(0, (ry0 - BOARD_Y) / SQ_SIZE);
        int sr1 = min(7, (ry0 + rh - 1 - BOARD_Y) / SQ_SIZE);

        for (int sr = sr0; sr <= sr1; sr++) {
            for (int sf = sf0; sf <= sf1; sf++) {
                int bsq = SQ(s2bFile(sf), s2bRank(sr));
                int ox = BOARD_X + sf * SQ_SIZE - rx0;
                int oy = BOARD_Y + sr * SQ_SIZE - ry0;
                drawSquareAt(s_animSpr, bsq, ox, oy, hideSq);
            }
        }

        s_pieceSpr.pushToSprite(&s_animSpr, curX - ANIM_HALF - rx0, curY - ANIM_HALF - ry0, TRANSP_COL);
        s_animSpr.pushSprite(rx0, ry0, 0, 0, rw, rh);

        prevX = curX;
        prevY = curY;

        while (millis() - tStart < frameMs) delay(1);
    }
}

// ── Top right icons (Power & Curved Undo) ────────────────────────────────
static void drawPowerButton() {
    disp->fillRect(PWR_BTN_X - 8, PWR_BTN_Y - 8, 17, 17, COL_BG);
    drawPowerIcon(*disp, PWR_BTN_X, PWR_BTN_Y, g_themeColor);
}
static bool hitPowerButton() {
    int dx=tx-PWR_BTN_X, dy=ty-PWR_BTN_Y;
    return (dx*dx+dy*dy <= (PWR_BTN_R+6)*(PWR_BTN_R+6));
}

static void goToSleep() {
    saveGame();
    saveSettings();
    ledOff();
    ledcDetachPin(LED_R_PIN); pinMode(LED_R_PIN, OUTPUT); digitalWrite(LED_R_PIN, HIGH);
    ledcDetachPin(LED_G_PIN); pinMode(LED_G_PIN, OUTPUT); digitalWrite(LED_G_PIN, HIGH);
    ledcDetachPin(LED_B_PIN); pinMode(LED_B_PIN, OUTPUT); digitalWrite(LED_B_PIN, HIGH);
    ledcWriteTone(SFX_CH, 0);
    disp->fillScreen(COL_BG);
    disp->setTextFont(2); disp->setTextColor(g_themeColor, COL_BG);
    disp->setTextDatum(MC_DATUM); disp->drawString("DORMINDO...", SCREEN_W/2, SCREEN_H/2);
    delay(450);
    blFadeTo(0);
    esp_sleep_enable_ext0_wakeup(GPIO_NUM_36, 0);
    esp_deep_sleep_start();
}

static void drawUndoButton() {
    disp->fillRect(UNDO_BTN_X - 8, UNDO_BTN_Y - 8, 17, 17, COL_BG);
    uint16_t col = (g_historyCount > 0) ? g_themeColor : COL_DIM_GRAY;
    drawUndoIcon(*disp, UNDO_BTN_X, UNDO_BTN_Y, col);
}
static bool hitUndoButton() {
    int dx=tx-UNDO_BTN_X, dy=ty-UNDO_BTN_Y;
    return (dx*dx+dy*dy <= (UNDO_BTN_R+6)*(UNDO_BTN_R+6));
}

static void performUndo() {
    if (g_historyCount == 0) return;
    clearHint();
    BoardState before = g_board.state;
    int oldCheck = g_checkKingSq;
    bool hadLast = g_hasLastMove;
    int oldFrom = g_lastMove.from, oldTo = g_lastMove.to;
    int oldSel = g_selected;

    g_aiPending = false;
    g_gameOver = false;
    g_gameResult = RESULT_NONE;
    g_endReason = END_NONE;
    g_endModal = false;

    g_historyCount--;
    g_board.state  = g_history[g_historyCount].board;
    g_whiteTimeMs  = g_history[g_historyCount].whiteMs;
    g_blackTimeMs  = g_history[g_historyCount].blackMs;
    g_posHashCount = g_history[g_historyCount].hashCount;
    g_lastClockTick = millis();

    g_selected = -1;
    g_numLegal = 0;
    g_hasLastMove = false;
    g_lastSAN[0] = '\0';
    updateCheckKingSq();

    for (int sq = 0; sq < 64; sq++) {
        bool dirty = (before.squares[sq] != g_board.state.squares[sq]) ||
                     (sq == oldCheck) || (sq == g_checkKingSq) || (sq == oldSel) ||
                     (hadLast && (sq == oldFrom || sq == oldTo));
        if (dirty) redrawSquare(sq);
    }

    drawEvalBar(true);
    drawCaptured();
    drawClocks(true);
    drawLastSAN();
    drawRightInfo();
    drawUndoButton();
    ledUpdateState();
    sfxSelect();
    saveGame();
}

// ── Board drawing ────────────────────────────────────────────────────────
static void drawBoard() {
    for (int sq = 0; sq < 64; sq++) {
        redrawSquare(sq);
    }
    int bx=BOARD_X-BOARD_BORDER, by=BOARD_Y-BOARD_BORDER;
    int bw=BOARD_W+BOARD_BORDER*2, bh=BOARD_H+BOARD_BORDER*2;
    disp->drawRoundRect(bx, by, bw, bh, 4, g_themeColor);
    disp->drawRoundRect(bx+1, by+1, bw-2, bh-2, 4, g_themeColor);
}

// ── Left panel: clocks, captured pieces, material advantage, last SAN ────
static void drawClockPill(int y, int32_t ms, bool active) {
    if (ms < 0) ms = 0;
    int totalSec = (ms + 999) / 1000;
    int mins = totalSec / 60;
    int secs = totalSec % 60;
    char buf[8];
    snprintf(buf, sizeof(buf), "%d:%02d", mins, secs);

    bool low = (totalSec <= 20);
    uint16_t bgCol  = active ? (low ? COL_RED : COL_PANEL) : COL_BG;
    uint16_t txtCol = active ? (low ? COL_WHITE : g_themeColor) : COL_MID_GRAY;
    uint16_t brdCol = active ? (low ? COL_RED : g_themeColor) : COL_DIM_GRAY;

    auto render = [&](TFT_eSPI &dst, int ox, int oy) {
        dst.fillRect(ox, oy, LPANEL_W, 16, COL_BG);
        dst.fillRoundRect(ox + 1, oy, LPANEL_W - 2, 15, 3, bgCol);
        dst.drawRoundRect(ox + 1, oy, LPANEL_W - 2, 15, 3, brdCol);
        dst.setTextFont(1);
        dst.setTextColor(txtCol, bgCol);
        dst.setTextDatum(MC_DATUM);
        dst.drawString(buf, ox + LPANEL_W / 2, oy + 7);
    };

    if (disp == &tft && s_clkSpr.created()) {
        render(s_clkSpr, 0, 0);
        s_clkSpr.pushSprite(LPANEL_X, y);
    } else {
        render(*disp, LPANEL_X, y);
    }
}

static void drawClocks(bool force) {
    if (g_clockMode == 0) {
        if (force) {
            disp->fillRect(LPANEL_X, 200, LPANEL_W, 17, COL_BG);
        }
        return;
    }
    int32_t wSec = (g_whiteTimeMs + 999) / 1000;
    int32_t bSec = (g_blackTimeMs + 999) / 1000;
    if (!force && wSec == g_lastDispW && bSec == g_lastDispB) return;
    g_lastDispW = wSec;
    g_lastDispB = bSec;

    bool flip = isBoardFlipped();
    // Top clock = opponent (Black normally, White if flipped)
    int32_t topMs = flip ? g_whiteTimeMs : g_blackTimeMs;
    int32_t botMs = flip ? g_blackTimeMs : g_whiteTimeMs;
    bool topActive = !g_gameOver && (flip ? (g_board.state.sideToMove > 0) : (g_board.state.sideToMove < 0));
    bool botActive = !g_gameOver && (flip ? (g_board.state.sideToMove < 0) : (g_board.state.sideToMove > 0));

    drawClockPill(4, topMs, topActive);
    drawClockPill(200, botMs, botActive);
}

static void drawLastSAN() {
    disp->fillRect(LPANEL_X, 219, LPANEL_W, 18, COL_BG);
    if (g_lastSAN[0] == '\0') return;
    disp->fillRoundRect(LPANEL_X + 1, 220, LPANEL_W - 2, 16, 3, COL_PANEL);
    disp->drawRoundRect(LPANEL_X + 1, 220, LPANEL_W - 2, 16, 3, COL_DIM_GRAY);
    disp->setTextFont(1);
    disp->setTextColor(g_themeColor, COL_PANEL);
    disp->setTextDatum(MC_DATUM);
    disp->drawString(g_lastSAN, LPANEL_CX, 228);
}

static void drawCaptured() {
    int yTop = (g_clockMode > 0) ? 22 : 4;
    int yBot = 198;
    disp->fillRect(LPANEL_X, yTop, LPANEL_W, yBot - yTop, COL_BG);

    int8_t on[2][8] = {{0}};
    const int8_t start[8] = {0, 8, 2, 2, 2, 1, 1, 0};
    const int matPts[8]   = {0, 1, 3, 3, 5, 9, 0, 0};
    int wMat = 0, bMat = 0;

    for (int sq = 0; sq < 64; sq++) {
        int8_t p = g_board.state.squares[sq];
        if (!p) continue;
        int8_t pt = Board::pieceType(p);
        if (pt < 1 || pt > 6) continue;
        if (p > 0) { on[0][pt]++; wMat += matPts[pt]; }
        else       { on[1][pt]++; bMat += matPts[pt]; }
    }

    // Top section = pieces captured by bottom player (opponent's lost pieces)
    bool flip = isBoardFlipped();
    int tookIdx = flip ? 0 : 1; // pieces belonging to top player that are off the board
    int lostIdx = flip ? 1 : 0; // pieces belonging to bottom player that are off the board
    int8_t tookSign = flip ? 1 : -1;
    int8_t lostSign = flip ? -1 : 1;

    int botAdv = flip ? (bMat - wMat) : (wMat - bMat);
    int topAdv = -botAdv;

    int bx = LPANEL_X + 10;
    int mid = LPANEL_CX;

    // Top header (TOOK/BLK + material advantage if bottom player leads)
    disp->setTextFont(1);
    disp->setTextDatum(TC_DATUM);
    char hdr[8];
    if (botAdv > 0) {
        snprintf(hdr, sizeof(hdr), "+%d", botAdv);
        disp->setTextColor(COL_EMERALD, COL_BG);
    } else {
        snprintf(hdr, sizeof(hdr), "%s", g_twoPlayer ? "PRT" : "CAP");
        disp->setTextColor(g_themeColor, COL_BG);
    }
    disp->drawString(hdr, mid, yTop);

    int idx = 0, py = yTop + 16;
    int maxTopIcons = (g_clockMode > 0) ? 8 : 10;
    for (int pt = QUEEN; pt >= PAWN; pt--) {
        int n = start[pt] - on[tookIdx][pt];
        for (int j = 0; j < n && idx < maxTopIcons; j++) {
            drawPieceSmall(*disp, bx + (idx % 2) * 16, py + (idx / 2) * 14, tookSign * pt);
            idx++;
        }
    }
    if (idx == 0) { disp->setTextColor(COL_DIM_GRAY, COL_BG); disp->drawString("-", mid, py + 2); }

    // Divider + bottom header
    int wy = 110;
    disp->drawFastHLine(LPANEL_X + 4, wy - 4, LPANEL_W - 8, COL_DIM_GRAY);
    if (topAdv > 0) {
        snprintf(hdr, sizeof(hdr), "+%d", topAdv);
        disp->setTextColor(COL_AMBER, COL_BG);
    } else {
        snprintf(hdr, sizeof(hdr), "%s", g_twoPlayer ? "BRC" : "PERD");
        disp->setTextColor(g_themeColor, COL_BG);
    }
    disp->drawString(hdr, mid, wy);

    idx = 0; wy += 16;
    for (int pt = QUEEN; pt >= PAWN; pt--) {
        int n = start[pt] - on[lostIdx][pt];
        for (int j = 0; j < n && idx < 10; j++) {
            drawPieceSmall(*disp, bx + (idx % 2) * 16, wy + (idx / 2) * 14, lostSign * pt);
            idx++;
        }
    }
    if (idx == 0) { disp->setTextColor(COL_DIM_GRAY, COL_BG); disp->drawString("-", mid, wy + 2); }
}

// ── Right panel: turn / animated AI thinking status (double-buffered) ────
static void drawRightInfoTo(TFT_eSPI &target, int ox, int oy) {
    target.fillRect(ox, oy, RPANEL_W, STATUS_H, COL_BG);
    int cx = ox + RPANEL_W / 2;
    int cy = oy + STATUS_H / 2;

    target.setTextFont(1);
    target.setTextDatum(MC_DATUM);

    if (g_gameOver) {
        target.setTextColor(COL_AMBER, COL_BG);
        if (g_gameResult==RESULT_WHITE_WIN) {
            target.drawString("BRC",   cx, cy-5);
            target.drawString("VENCE", cx, cy+5);
        } else if (g_gameResult==RESULT_BLACK_WIN) {
            target.drawString("PRT",   cx, cy-5);
            target.drawString("VENCE", cx, cy+5);
        } else {
            target.drawString("EMPATE", cx, cy);
        }
        return;
    }

    if (g_aiThinking) {
        target.setTextColor(COL_CYAN, COL_BG);
        target.drawString("IA", cx, cy - 5);
        const char *dots[4] = {".", "..", "...", "...."};
        target.drawString(dots[g_thinkTick & 3], cx, cy + 5);
        return;
    }

    if (g_board.inCheck()) {
        target.setTextColor(COL_RED, COL_BG);
        target.drawString("XEQUE", cx, cy-5);
        target.setTextColor(g_themeColor, COL_BG);
        if (g_twoPlayer) {
            target.drawString(g_board.state.sideToMove>0 ? "BRC" : "PRT", cx, cy+5);
        } else {
            bool yourTurn = (g_board.state.sideToMove == g_playerSide);
            target.drawString(yourTurn ? "VOCE" : "IA", cx, cy+5);
        }
        return;
    }

    target.setTextColor(g_themeColor, COL_BG);
    if (g_twoPlayer) {
        target.drawString("VEZ", cx, cy-5);
        target.drawString(g_board.state.sideToMove>0 ? "BRC" : "PRT", cx, cy+5);
    } else {
        bool yourTurn = (g_board.state.sideToMove == g_playerSide);
        target.drawString(yourTurn ? "SUA" : "IA",    cx, cy-5);
        target.drawString(yourTurn ? "VEZ" : "PENSA", cx, cy+5);
    }
}

static void drawRightInfo() {
    if (disp == &tft && s_infoSpr.created()) {
        drawRightInfoTo(s_infoSpr, 0, 0);
        s_infoSpr.pushSprite(RPANEL_X, STATUS_Y);
    } else {
        drawRightInfoTo(*disp, RPANEL_X, STATUS_Y);
    }
}

static void onEngineProgress(int tick) {
    g_thinkTick = tick;
    drawRightInfo();
}

// ── Tactile right-panel buttons (vector icons + press flash) ─────────────
static void drawPillBtn(int y, uint16_t borderCol, bool pressed) {
    uint16_t fill = pressed ? borderCol : COL_PANEL;
    disp->fillRoundRect(BTN_X, y, BTN_W, BTN_H, 4, fill);
    disp->drawRoundRect(BTN_X, y, BTN_W, BTN_H, 4, borderCol);
}

static void drawHintButton(bool pressed) {
    uint16_t col = (g_hintFrom >= 0) ? COL_HINT : g_themeColor;
    uint16_t fg  = pressed ? COL_BG : col;
    drawPillBtn(HINT_BTN_Y, col, pressed);
    drawHintIcon(*disp, BTN_X + 9, HINT_BTN_Y + BTN_H/2, fg);
    disp->setTextFont(1);
    disp->setTextColor(fg, pressed ? col : COL_PANEL);
    disp->setTextDatum(MC_DATUM);
    disp->drawString("DCA", BTN_X + 25, HINT_BTN_Y + BTN_H/2);
}

static void drawLvlButton(bool pressed) {
    uint16_t col = g_twoPlayer ? COL_LIGHT_GRAY :
                   (g_difficulty == DIFF_HARD ? COL_RED :
                   (g_difficulty == DIFF_EASY ? COL_EMERALD : g_themeColor));
    uint16_t fg  = pressed ? COL_BG : col;
    drawPillBtn(LVL_BTN_Y, col, pressed);
    if (g_twoPlayer) {
        disp->setTextFont(1);
        disp->setTextColor(fg, pressed ? col : COL_PANEL);
        disp->setTextDatum(MC_DATUM);
        disp->drawString("2J", BTN_X + BTN_W/2, LVL_BTN_Y + BTN_H/2);
    } else {
        drawLevelBars(*disp, BTN_X + 11, LVL_BTN_Y + BTN_H/2, g_difficulty, fg, COL_DIM_GRAY);
        disp->setTextFont(1);
        disp->setTextColor(fg, pressed ? col : COL_PANEL);
        disp->setTextDatum(MC_DATUM);
        const char *tag = (g_difficulty==DIFF_EASY) ? "F" : (g_difficulty==DIFF_HARD ? "D" : "M");
        disp->drawString(tag, BTN_X + 27, LVL_BTN_Y + BTN_H/2);
    }
}

static void drawNewButton(bool pressed) {
    bool confirming = (g_newConfirmUntil > 0 && millis() < g_newConfirmUntil);
    uint16_t col = confirming ? COL_AMBER : g_themeColor;
    uint16_t fg  = pressed ? COL_BG : col;
    drawPillBtn(NEW_BTN_Y, col, pressed);
    disp->setTextFont(1);
    disp->setTextColor(fg, pressed ? col : COL_PANEL);
    disp->setTextDatum(MC_DATUM);
    disp->drawString(confirming ? "OK?" : "NOVO", BTN_X + BTN_W/2, NEW_BTN_Y + BTN_H/2);
}

static void drawCfgButton(bool pressed) {
    uint16_t col = g_themeColor;
    uint16_t fg  = pressed ? COL_BG : col;
    drawPillBtn(CFG_BTN_Y, col, pressed);
    drawGearIcon(*disp, BTN_X + BTN_W/2, CFG_BTN_Y + BTN_H/2, fg);
}

static void drawThemeIcon() {
    disp->fillCircle(THEME_ICON_X, THEME_ICON_Y, THEME_ICON_R, COL_PANEL);
    disp->fillCircle(THEME_ICON_X, THEME_ICON_Y, THEME_ICON_R - 2, g_theme->sqLight);
    disp->fillCircle(THEME_ICON_X, THEME_ICON_Y, 3, g_themeColor);
    disp->drawCircle(THEME_ICON_X, THEME_ICON_Y, THEME_ICON_R, g_themeColor);
}

static bool hitRect(int x, int y, int w, int h) {
    return tx >= x && tx <= x + w && ty >= y && ty <= y + h;
}
static bool hitStatus()  { return hitRect(RPANEL_X, STATUS_Y, RPANEL_W, STATUS_H); }
static bool hitHintBtn() { return hitRect(BTN_X-1, HINT_BTN_Y-2, BTN_W+2, BTN_H+4); }
static bool hitLvlBtn()  { return hitRect(BTN_X-1, LVL_BTN_Y-2,  BTN_W+2, BTN_H+4); }
static bool hitNewGame() { return hitRect(BTN_X-1, NEW_BTN_Y-2,  BTN_W+2, BTN_H+4); }
static bool hitCfgBtn()  { return hitRect(BTN_X-1, CFG_BTN_Y-2,  BTN_W+2, BTN_H+4); }
static bool hitThemeIcon() {
    int dx=tx-THEME_ICON_X, dy=ty-THEME_ICON_Y;
    return (dx*dx+dy*dy <= (THEME_ICON_R+6)*(THEME_ICON_R+6));
}

static unsigned long g_themeHoldStart = 0;
static void checkThemeLongPress() {
    if (g_inConfig || g_promoPending || g_endModal) { g_themeHoldStart = 0; return; }
    if (!g_touchActive || !hitThemeIcon()) { g_themeHoldStart = 0; return; }
    if (g_themeHoldStart == 0) { g_themeHoldStart = millis(); return; }
    if (millis() - g_themeHoldStart > 800) {
        g_themeHoldStart = 0;
        int rot = (touchGetRotation() + 1) % 4;
        touchSetRotation(rot);
        s_infoSpr.fillSprite(COL_BG);
        s_infoSpr.setTextFont(1);
        s_infoSpr.setTextColor(COL_AMBER, COL_BG);
        s_infoSpr.setTextDatum(MC_DATUM);
        char buf[8]; snprintf(buf, sizeof(buf), "TOQ:%d", rot);
        s_infoSpr.drawString(buf, RPANEL_W/2, STATUS_H/2);
        s_infoSpr.pushSprite(RPANEL_X, STATUS_Y);
        delay(600);
        drawRightInfo();
    }
}

// ── Full redraw (boot, theme change, menu close, new game) ───────────────
static void redrawAll() {
    disp->fillScreen(COL_BG);
    drawBoard();
    drawEvalBar(false);
    drawCaptured();
    drawClocks(true);
    drawLastSAN();
    drawPowerButton();
    drawUndoButton();
    drawRightInfo();
    drawHintButton();
    drawLvlButton();
    drawNewButton();
    drawCfgButton();
    drawThemeIcon();
    ledUpdateState();
}

// ── End-of-game modal card ───────────────────────────────────────────────
static const char* endReasonText() {
    switch (g_endReason) {
        case END_CHECKMATE:    return "Xeque-mate";
        case END_STALEMATE:    return "Afogamento";
        case END_50MOVE:       return "Regra 50 lances";
        case END_INSUFFICIENT: return "Mat. insuficiente";
        case END_REPETITION:   return "Repeticao 3x";
        case END_TIMEOUT:      return "Tempo esgotado";
        default:               return "Fim de jogo";
    }
}

static void drawEndModal() {
    const int mx = 46, my = 46, mw = 228, mh = 148;
    disp->fillRoundRect(mx, my, mw, mh, 8, COL_BG);
    disp->drawRoundRect(mx, my, mw, mh, 8, g_themeColor);
    disp->drawRoundRect(mx+1, my+1, mw-2, mh-2, 8, g_themeColor);

    const char *title = "EMPATE";
    uint16_t titleCol = COL_AMBER;
    if (g_gameResult == RESULT_WHITE_WIN) {
        if (g_twoPlayer) { title = "BRC VENCE!"; titleCol = COL_EMERALD; }
        else if (g_playerSide > 0) { title = "VITORIA!"; titleCol = COL_EMERALD; }
        else { title = "DERROTA"; titleCol = COL_RED; }
    } else if (g_gameResult == RESULT_BLACK_WIN) {
        if (g_twoPlayer) { title = "PRT VENCE!"; titleCol = COL_EMERALD; }
        else if (g_playerSide < 0) { title = "VITORIA!"; titleCol = COL_EMERALD; }
        else { title = "DERROTA"; titleCol = COL_RED; }
    }

    // Header bar
    disp->fillRoundRect(mx + 6, my + 6, mw - 12, 34, 5, COL_PANEL);
    disp->setTextFont(4);
    disp->setTextColor(titleCol, COL_PANEL);
    disp->setTextDatum(MC_DATUM);
    disp->drawString(title, mx + mw/2, my + 24);

    // Reason + stats
    disp->setTextFont(2);
    disp->setTextColor(COL_WHITE, COL_BG);
    disp->setTextDatum(MC_DATUM);
    disp->drawString(endReasonText(), mx + mw/2, my + 62);

    char stats[36];
    const char *modeStr = g_twoPlayer ? "2 Jog." :
                          (g_difficulty==DIFF_EASY ? "IA Facil" :
                          (g_difficulty==DIFF_HARD ? "IA Dificil" : "IA Medio"));
    snprintf(stats, sizeof(stats), "Lances: %d  |  %s", g_board.state.fullMoveNumber, modeStr);
    disp->setTextFont(1);
    disp->setTextColor(COL_LIGHT_GRAY, COL_BG);
    disp->drawString(stats, mx + mw/2, my + 88);

    // Buttons: REVANCHE (left) | VER JOGO (right)
    disp->fillRoundRect(mx + 12, my + 106, 98, 30, 5, g_themeColor);
    disp->setTextFont(2);
    disp->setTextColor(COL_BG, g_themeColor);
    disp->drawString("REVANCHE", mx + 61, my + 121);

    disp->fillRoundRect(mx + 118, my + 106, 98, 30, 5, COL_PANEL);
    disp->drawRoundRect(mx + 118, my + 106, 98, 30, 5, g_themeColor);
    disp->setTextColor(g_themeColor, COL_PANEL);
    disp->drawString("VER JOGO", mx + 167, my + 121);
}

static void startNewGame();

static void handleEndModalTouch() {
    if (!g_touchDownEdge) return;
    const int mx = 46, my = 46;
    // REMATCH
    if (hitRect(mx + 10, my + 102, 102, 38)) {
        g_endModal = false;
        while (touchIsHeld()) delay(20);
        g_touchActive = false; g_lastTouchSq = -1;
        startNewGame();
        return;
    }
    // VIEW BOARD
    if (hitRect(mx + 116, my + 102, 102, 38)) {
        g_endModal = false;
        sfxSelect();
        while (touchIsHeld()) delay(20);
        g_touchActive = false; g_lastTouchSq = -1;
        drawBoard();
        return;
    }
}

// ── Pawn promotion picker popup (2x2) ────────────────────────────────────
static const int8_t PROMO_OPTS[4] = {QUEEN, ROOK, BISHOP, KNIGHT};
static const char*  PROMO_LBL[4]  = {"D", "T", "B", "C"};

static void drawPromoPopup() {
    const int px = 85, py = 40, pw = 156, ph = 160;
    disp->fillRoundRect(px, py, pw, ph, 8, COL_BG);
    disp->drawRoundRect(px, py, pw, ph, 8, g_themeColor);
    disp->drawRoundRect(px+1, py+1, pw-2, ph-2, 8, g_themeColor);

    disp->setTextFont(2);
    disp->setTextColor(g_themeColor, COL_BG);
    disp->setTextDatum(TC_DATUM);
    disp->drawString("PROMOVER", px + pw/2, py + 8);

    const int cw = 64, ch = 56, gap = 8;
    const int gx = px + (pw - (cw*2 + gap)) / 2;
    const int gy = py + 32;

    for (int i = 0; i < 4; i++) {
        int col = i % 2, row = i / 2;
        int bx = gx + col * (cw + gap);
        int by = gy + row * (ch + gap);
        disp->fillRoundRect(bx, by, cw, ch, 5, COL_PANEL);
        disp->drawRoundRect(bx, by, cw, ch, 5, g_themeColor);
        drawPiece(*disp, bx + cw/2, by + ch/2 - 5, g_promoSide * PROMO_OPTS[i], 26);
        disp->setTextFont(1);
        disp->setTextColor(COL_LIGHT_GRAY, COL_PANEL);
        disp->setTextDatum(BC_DATUM);
        disp->drawString(PROMO_LBL[i], bx + cw/2, by + ch - 3);
    }
}

static void restorePromoArea() {
    for (int sr = 1; sr <= 6; sr++) {
        for (int sf = 1; sf <= 6; sf++) {
            redrawSquare(SQ(s2bFile(sf), s2bRank(sr)));
        }
    }
}

// ── Settings menu overlay (CFG — all controls on 1 clean screen) ─────────
static void drawCfgTile(int x, int y, int w, int h, const char *title, const char *val,
                        uint16_t accent, bool swatch=false, uint16_t swatchCol=0) {
    disp->fillRoundRect(x, y, w, h, 5, COL_PANEL);
    disp->drawRoundRect(x, y, w, h, 5, accent);
    disp->setTextFont(1);
    disp->setTextColor(COL_LIGHT_GRAY, COL_PANEL);
    disp->setTextDatum(TC_DATUM);
    disp->drawString(title, x + w/2, y + 4);

    if (swatch) {
        disp->fillRoundRect(x + 20, y + 16, w - 40, 15, 3, swatchCol);
        disp->drawRoundRect(x + 20, y + 16, w - 40, 15, 3, COL_WHITE);
    } else {
        disp->setTextFont(2);
        disp->setTextColor(accent, COL_PANEL);
        disp->setTextDatum(BC_DATUM);
        disp->drawString(val, x + w/2, y + h - 3);
    }
}

static void drawConfigMenu() {
    const int mx = 12, my = 5, mw = 296, mh = 230;
    disp->fillScreen(COL_BG);
    disp->drawRoundRect(mx, my, mw, mh, 8, g_themeColor);
    disp->drawRoundRect(mx+1, my+1, mw-2, mh-2, 8, g_themeColor);

    disp->setTextFont(2);
    disp->setTextColor(g_themeColor, COL_BG);
    disp->setTextDatum(TC_DATUM);
    disp->drawString("AJUSTES", SCREEN_W/2, my + 5);

    // Row 1 (y=28, h=37): NIVEL IA | MODO
    const char *diffTxt = (g_difficulty==DIFF_EASY) ? "FACIL" : (g_difficulty==DIFF_HARD ? "DIFICIL" : "MEDIO");
    uint16_t diffCol = (g_difficulty==DIFF_HARD) ? COL_RED : (g_difficulty==DIFF_EASY ? COL_EMERALD : g_themeColor);
    drawCfgTile(22, 28, 132, 37, "NIVEL IA", diffTxt, diffCol);
    drawCfgTile(166, 28, 132, 37, "MODO", g_twoPlayer ? "2 JOG." : "VS IA", g_themeColor);

    // Row 2 (y=71, h=37): JOGAR DE | RELOGIO
    const char *sideTxt = g_twoPlayer ? "AMBAS" : (g_playerSide > 0 ? "BRANCAS" : "PRETAS");
    drawCfgTile(22, 71, 132, 37, "JOGAR DE", sideTxt, g_twoPlayer ? COL_DIM_GRAY : g_themeColor);
    const char *clkNames[4] = {"NAO", "3 MIN", "5 MIN", "10 MIN"};
    drawCfgTile(166, 71, 132, 37, "RELOGIO", clkNames[g_clockMode], g_clockMode ? COL_AMBER : COL_LIGHT_GRAY);

    // Row 3 (y=114, h=37): TEMA | COR PRETAS
    drawCfgTile(22, 114, 132, 37, "TEMA", g_theme->name, g_themeColor);
    if (g_useCustomAiColor) {
        drawCfgTile(166, 114, 132, 37, "COR PRETAS", "", g_aiPieceColor, true, g_aiPieceColor);
    } else {
        drawCfgTile(166, 114, 132, 37, "COR PRETAS", "AUTO", g_theme->blackOut);
    }

    // Row 4 (y=157, h=33): LED | SOM | AUTODIM
    drawCfgTile(22,  157, 86, 33, "LED",     g_ledEnabled ? "SIM" : "NAO", g_ledEnabled ? COL_EMERALD : COL_DIM_GRAY);
    drawCfgTile(117, 157, 86, 33, "SOM",     g_sfxEnabled ? "SIM" : "NAO", g_sfxEnabled ? COL_EMERALD : COL_DIM_GRAY);
    drawCfgTile(212, 157, 86, 33, "AUTODIM", g_autoDim    ? "SIM" : "NAO", g_autoDim    ? COL_EMERALD : COL_DIM_GRAY);

    // Footer: VOLTAR
    disp->fillRoundRect(96, 198, 128, 29, 6, g_themeColor);
    disp->setTextFont(2);
    disp->setTextColor(COL_BG, g_themeColor);
    disp->setTextDatum(MC_DATUM);
    disp->drawString("VOLTAR", SCREEN_W/2, 212);
}

static void handleConfigTouch() {
    if (!g_touchDownEdge) return;

    if (hitRect(22, 28, 132, 37)) {
        g_difficulty = (g_difficulty + 1) % 3;
        engineSetDifficulty(g_difficulty);
        saveSettings(); sfxSelect(); drawConfigMenu();
        return;
    }
    if (hitRect(166, 28, 132, 37)) {
        g_twoPlayer = !g_twoPlayer;
        g_aiPending = false;
        saveSettings(); sfxSelect(); drawConfigMenu();
        return;
    }
    if (hitRect(22, 71, 132, 37) && !g_twoPlayer) {
        g_playerSide = -g_playerSide;
        g_selected = -1; g_numLegal = 0; clearHint();
        saveSettings(); sfxSelect(); drawConfigMenu();
        return;
    }
    if (hitRect(166, 71, 132, 37)) {
        g_clockMode = (g_clockMode + 1) % 4;
        g_whiteTimeMs = CLOCK_INIT_MS[g_clockMode];
        g_blackTimeMs = CLOCK_INIT_MS[g_clockMode];
        g_lastDispW = g_lastDispB = -1;
        saveSettings(); sfxSelect(); drawConfigMenu();
        return;
    }
    if (hitRect(22, 114, 132, 37)) {
        themeNext();
        applyAiColorChoice();
        sfxSelect(); drawConfigMenu();
        return;
    }
    if (hitRect(166, 114, 132, 37)) {
        g_aiColorIdx = (g_aiColorIdx + 1) % AI_COLOR_COUNT;
        applyAiColorChoice();
        saveSettings(); sfxSelect(); drawConfigMenu();
        return;
    }
    if (hitRect(22, 157, 86, 33)) {
        g_ledEnabled = !g_ledEnabled;
        saveSettings(); ledUpdateState(); sfxSelect(); drawConfigMenu();
        return;
    }
    if (hitRect(117, 157, 86, 33)) {
        g_sfxEnabled = !g_sfxEnabled;
        saveSettings(); sfxSelect(); drawConfigMenu();
        return;
    }
    if (hitRect(212, 157, 86, 33)) {
        g_autoDim = !g_autoDim;
        saveSettings(); sfxSelect(); drawConfigMenu();
        return;
    }
    if (hitRect(86, 194, 148, 38)) {
        g_inConfig = false;
        g_lastClockTick = millis();
        sfxSelect();
        while (touchIsHeld()) delay(20);
        g_touchActive = false; g_lastTouchSq = -1;
        redrawAll();
        if (!g_twoPlayer && !g_gameOver && g_board.state.sideToMove != g_playerSide) {
            g_aiPending = true;
            g_aiPendingTime = millis() + AI_THINK_DELAY;
            ledUpdateState();
        }
        return;
    }
}

// ── Serial debug ─────────────────────────────────────────────────────────
static void debugBoard() {
    Serial.println("--- Board ---");
    for (int r=7; r>=0; r--) {
        for (int f=0; f<8; f++) { Serial.print(Board::pieceChar(g_board.state.squares[SQ(f,r)])); Serial.print(' '); }
        Serial.println();
    }
    Serial.printf("Side:%s Diff:%d Mode:%s Theme:%s Eval:%d\n",
                  g_board.state.sideToMove>0?"W":"B", g_difficulty,
                  g_twoPlayer?"2P":"AI", g_theme->name, engineEvaluate(g_board));
    Move mv[256]; int n = g_board.genMoves(mv, 256);
    Serial.print("Legal moves: "); Serial.println(n);
    Serial.flush();
}

// ── Selection clear & select (zero-flicker partial updates) ──────────────
static void clearSelection() {
    if (g_selected < 0) return;
    int oldSel = g_selected;
    int oldNum = g_numLegal;
    int8_t oldTargets[64];
    int nTargets = 0;
    for (int i = 0; i < oldNum && nTargets < 64; i++) {
        int8_t t = g_legalMoves[i].to;
        bool dup = false;
        for (int j = 0; j < nTargets; j++) if (oldTargets[j] == t) { dup = true; break; }
        if (!dup) oldTargets[nTargets++] = t;
    }
    g_selected = -1;
    g_numLegal = 0;

    redrawSquare(oldSel);
    for (int i = 0; i < nTargets; i++) {
        redrawSquare(oldTargets[i]);
    }
}

static void selectPieceAt(int sq) {
    g_selected = sq;
    Move all[256]; int n = g_board.genMoves(all, 256);
    g_numLegal = 0;
    for (int i = 0; i < n; i++) if (all[i].from == sq) g_legalMoves[g_numLegal++] = all[i];

    redrawSquare(sq);
    bool drawn[64] = {false};
    for (int i = 0; i < g_numLegal; i++) {
        int to = g_legalMoves[i].to;
        if (!drawn[to]) { drawn[to] = true; redrawSquare(to); }
    }
    sfxSelect();
}

// ── Start new game ───────────────────────────────────────────────────────
static void startNewGame() {
    g_board.setStartPos();
    g_selected = -1; g_numLegal = 0;
    g_gameOver = false; g_gameResult = RESULT_NONE; g_endReason = END_NONE;
    g_endModal = false;
    g_hasLastMove = false;
    g_lastSAN[0] = '\0';
    g_checkKingSq = -1;
    g_hintFrom = g_hintTo = -1;
    g_historyCount = 0;
    g_posHashCount = 0;
    recordCurrentHash();
    g_aiPending = false;
    g_aiThinking = false;
    g_promoPending = false;
    g_newConfirmUntil = 0;
    g_whiteTimeMs = CLOCK_INIT_MS[g_clockMode];
    g_blackTimeMs = CLOCK_INIT_MS[g_clockMode];
    g_lastClockTick = millis();
    g_lastDispW = g_lastDispB = -1;
    g_evalRatio = 0.5f;
    clearSavedGame();
    redrawAll();
    sfxMove();
    Serial.println("New game");
    if (!g_twoPlayer && g_playerSide < 0) {
        g_aiPending = true;
        g_aiPendingTime = millis() + AI_THINK_DELAY;
        ledUpdateState();
    }
}

// ── Shared zero-flicker animated move execution (Human & AI) ─────────────
static bool applyMoveAnimated(const Move &chosen) {
    clearHint();
    if (g_selected >= 0) clearSelection();

    if (g_hasLastMove) {
        int oldFrom = g_lastMove.from, oldTo = g_lastMove.to;
        g_hasLastMove = false;
        redrawSquare(oldFrom);
        redrawSquare(oldTo);
    }

    Board beforeBoard = g_board;
    int oldCheck = g_checkKingSq;
    int8_t movingPiece = g_board.state.squares[chosen.from];
    int8_t pt = Board::pieceType(movingPiece);
    bool isCap = (chosen.captured != 0) || (g_board.state.squares[chosen.to] != 0);
    bool isEP = (pt == PAWN && chosen.to == g_board.state.epSquare);
    int epCapSq = isEP ? SQ(SQ_FILE(chosen.to), SQ_RANK(chosen.from)) : -1;

    bool isCastle = (pt == KING && abs(SQ_FILE(chosen.to) - SQ_FILE(chosen.from)) == 2);
    int rookFrom = -1, rookTo = -1;
    int8_t rookPiece = 0;
    if (isCastle) {
        int r = SQ_RANK(chosen.from);
        if (SQ_FILE(chosen.to) > SQ_FILE(chosen.from)) {
            rookFrom = SQ(7, r); rookTo = SQ(5, r);
        } else {
            rookFrom = SQ(0, r); rookTo = SQ(3, r);
        }
        rookPiece = g_board.state.squares[rookFrom];
    }

    // Slide moving piece smoothly
    animatePieceSlide(chosen.from, chosen.to, movingPiece, chosen.from);

    if (!g_board.makeMove(chosen)) {
        redrawSquare(chosen.from);
        redrawSquare(chosen.to);
        return false;
    }

    // Slide rook smoothly on castling
    if (isCastle && rookFrom >= 0) {
        redrawSquare(chosen.from);
        redrawSquare(chosen.to);
        animatePieceSlide(rookFrom, rookTo, rookPiece, rookTo);
    }

    recordCurrentHash();
    g_lastMove = chosen;
    g_hasLastMove = true;
    Board::formatSAN(beforeBoard, chosen, g_board, g_lastSAN, sizeof(g_lastSAN));
    updateCheckKingSq();
    evaluateGameEnd();

    // Redraw ONLY changed squares via offscreen square sprite
    redrawSquare(chosen.from);
    redrawSquare(chosen.to);
    if (isEP && epCapSq >= 0) redrawSquare(epCapSq);
    if (isCastle && rookFrom >= 0) { redrawSquare(rookFrom); redrawSquare(rookTo); }
    if (oldCheck >= 0 && oldCheck != chosen.from && oldCheck != chosen.to) redrawSquare(oldCheck);
    if (g_checkKingSq >= 0) redrawSquare(g_checkKingSq);

    // Partial side-panel updates (zero flicker!)
    drawEvalBar(true);
    drawLastSAN();
    drawRightInfo();
    drawUndoButton();
    drawHintButton();
    drawClocks(true);
    if (isCap) drawCaptured();
    ledUpdateState();

    if (g_gameOver) {
        sfxGameOver();
        g_endModal = true;
        drawEndModal();
    } else if (g_board.inCheck()) {
        sfxCheck();
    } else if (isCap) {
        sfxCapture();
    } else {
        sfxMove();
    }

    g_lastClockTick = millis();
    saveGame();
    return true;
}

// ── AI move ──────────────────────────────────────────────────────────────
static void doAIMove() {
    g_aiThinking = true;
    g_thinkTick = 0;
    drawRightInfo();
    ledUpdateState();

    unsigned long t0 = millis();
    Move bestMove;
    bool engOk = engineThink(g_board, bestMove, onEngineProgress);
    unsigned long elapsed = millis() - t0;

    g_aiThinking = false;

    // Deduct AI thinking time from AI's clock if clock is enabled
    if (g_clockMode > 0 && !g_gameOver) {
        if (g_board.state.sideToMove > 0) g_whiteTimeMs -= (int32_t)elapsed;
        else                              g_blackTimeMs -= (int32_t)elapsed;
    }

    if (!engOk) {
        Move all[256]; int n = g_board.genMoves(all, 256);
        if (n == 0) {
            evaluateGameEnd();
            drawRightInfo();
            ledUpdateState();
            if (g_gameOver) { g_endModal = true; drawEndModal(); }
            return;
        }
        bestMove = all[0];
    }

    applyMoveAnimated(bestMove);
}

// ── Execute human move ───────────────────────────────────────────────────
static void executeHumanMove(int fromSq, int toSq, int8_t promoChoice) {
    Move all[256]; int n = g_board.genMoves(all, 256);
    Move chosen; bool found = false;
    for (int i = 0; i < n; i++) {
        if (all[i].from == fromSq && all[i].to == toSq) {
            if (promoChoice == 0 || all[i].promo == promoChoice) {
                chosen = all[i]; found = true; break;
            }
        }
    }
    if (!found) { clearSelection(); return; }

    if (g_historyCount >= MAX_HISTORY) {
        memmove(&g_history[0], &g_history[1], (MAX_HISTORY - 1) * sizeof(UndoSnap));
        g_historyCount = MAX_HISTORY - 1;
    }
    g_history[g_historyCount].board     = g_board.state;
    g_history[g_historyCount].whiteMs   = g_whiteTimeMs;
    g_history[g_historyCount].blackMs   = g_blackTimeMs;
    g_history[g_historyCount].hashCount = g_posHashCount;
    g_historyCount++;

    if (!applyMoveAnimated(chosen)) {
        g_historyCount--;
        return;
    }

    if (!g_twoPlayer && !g_gameOver && g_board.state.sideToMove != g_playerSide) {
        g_aiPending = true;
        g_aiPendingTime = millis() + 80;
        ledUpdateState();
    }
}

static void handlePlayerMove(int toSquare) {
    int8_t p = g_board.state.squares[g_selected];
    int dr = SQ_RANK(toSquare);
    if (Board::pieceType(p) == PAWN && (dr == 7 || dr == 0)) {
        g_promoPending = true;
        g_promoFrom = g_selected;
        g_promoTo   = toSquare;
        g_promoSide = g_board.state.sideToMove;
        clearSelection();
        sfxSelect();
        drawPromoPopup();
        return;
    }
    executeHumanMove(g_selected, toSquare, 0);
}

static void handlePromoTouch() {
    if (!g_touchDownEdge) return;
    const int px = 85, py = 40, pw = 156;
    const int cw = 64, ch = 56, gap = 8;
    const int gx = px + (pw - (cw*2 + gap)) / 2;
    const int gy = py + 32;

    for (int i = 0; i < 4; i++) {
        int col = i % 2, row = i / 2;
        int bx = gx + col * (cw + gap);
        int by = gy + row * (ch + gap);
        if (hitRect(bx, by, cw, ch)) {
            g_promoPending = false;
            while (touchIsHeld()) delay(20);
            g_touchActive = false; g_lastTouchSq = -1;
            restorePromoArea();
            executeHumanMove(g_promoFrom, g_promoTo, PROMO_OPTS[i]);
            return;
        }
    }
}

// ── Hint action ──────────────────────────────────────────────────────────
static void triggerHint() {
    if (g_gameOver || g_aiThinking || g_aiPending) return;
    if (!g_twoPlayer && g_board.state.sideToMove != g_playerSide) return;

    clearHint();
    if (g_selected >= 0) clearSelection();

    drawHintButton(true);
    Move hint;
    bool ok = engineHint(g_board, hint);
    if (ok) {
        g_hintFrom = hint.from;
        g_hintTo   = hint.to;
        redrawSquare(g_hintFrom);
        redrawSquare(g_hintTo);
        sfxHint();
    }
    drawHintButton(false);
}

// ── Clock tick (runs smoothly in loop while playing) ─────────────────────
static void tickClock() {
    if (g_clockMode == 0 || g_gameOver || g_inConfig || g_promoPending || g_endModal) {
        g_lastClockTick = millis();
        return;
    }
    // Don't tick before the very first move of a fresh game
    if (g_board.state.fullMoveNumber == 1 && g_board.state.sideToMove > 0 && g_historyCount == 0 && !g_hasLastMove) {
        g_lastClockTick = millis();
        return;
    }

    unsigned long now = millis();
    uint32_t dt = now - g_lastClockTick;
    if (dt < 250) return;
    g_lastClockTick = now;

    if (g_board.state.sideToMove > 0) {
        g_whiteTimeMs -= (int32_t)dt;
        if (g_whiteTimeMs <= 0) {
            g_whiteTimeMs = 0;
            g_gameOver = true;
            g_gameResult = RESULT_BLACK_WIN;
            g_endReason = END_TIMEOUT;
        }
    } else {
        g_blackTimeMs -= (int32_t)dt;
        if (g_blackTimeMs <= 0) {
            g_blackTimeMs = 0;
            g_gameOver = true;
            g_gameResult = RESULT_WHITE_WIN;
            g_endReason = END_TIMEOUT;
        }
    }

    drawClocks(false);

    if (g_gameOver) {
        g_aiPending = false;
        drawRightInfo();
        drawEvalBar(true);
        ledUpdateState();
        sfxGameOver();
        g_endModal = true;
        drawEndModal();
        saveGame();
    }
}

// ── Serial capture ───────────────────────────────────────────────────────
static void handleSerialCapture() {
    TFT_eSprite spr(&tft); spr.setColorDepth(8);
    uint8_t *fb=(uint8_t*)spr.createSprite(SCREEN_W,SCREEN_H);
    if (!fb) { Serial.print("OOM:"); Serial.println(ESP.getMaxAllocHeap()); return; }
    auto *pv=disp; disp=&spr; redrawAll(); disp=pv;
    Serial.print("RGB332:"); Serial.write(fb,SCREEN_W*SCREEN_H); Serial.flush();
    spr.deleteSprite();
}

// ── Display orientation (ST7789 native + legacy 2USB fallback) ───────────
static uint8_t s_madctl=0x80;
static int s_dispRot=1;
static bool s_dispInv=false;

static void applyOrientation() {
#if defined(ST7789_DRIVER)
    tft.setRotation(s_dispRot);
    tft.invertDisplay(s_dispInv);
#elif CYD_USB_VERSION==2
    tft.setRotation(1); tft.writecommand(TFT_MADCTL); tft.writedata(s_madctl);
#else
    tft.setRotation(1);
#endif
}

// ── Splash screen ────────────────────────────────────────────────────────
static void showSplash() {
    disp->fillScreen(COL_BG);
    int cy = 68;
    int sp = 48, sx0 = (SCREEN_W - sp * 3) / 2;
    drawPieceOutline(*disp, sx0,        cy,  ROOK,  38);
    drawPieceOutline(*disp, sx0 + sp,   cy,  KING,  42);
    drawPieceOutline(*disp, sx0 + sp*2, cy, -QUEEN, 42);
    drawPieceOutline(*disp, sx0 + sp*3, cy, -ROOK,  38);

    disp->setTextFont(4);
    disp->setTextColor(g_themeColor, COL_BG);
    disp->setTextDatum(MC_DATUM);
    disp->drawString("XADREZ CYD", SCREEN_W/2, cy + 56);

    disp->drawFastHLine(SCREEN_W/2 - 64, cy + 74, 128, COL_DIM_GRAY);

    disp->setTextFont(2);
    disp->setTextColor(COL_LIGHT_GRAY, COL_BG);
    const char *sub = g_twoPlayer ? "2 Jogadores  |  FIDE" :
                      (g_difficulty==DIFF_EASY ? "IA: Facil  |  Livro" :
                       (g_difficulty==DIFF_HARD ? "IA: Dificil  |  Livro" : "IA: Medio  |  Livro"));
    disp->drawString(sub, SCREEN_W/2, cy + 92);
}

// ── Setup ────────────────────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    randomSeed(analogRead(34)+micros());

    themeInit();
    loadSettings();
    ledInit();
    sfxInit();

    bool hasSavedGame = loadGame();

    tft.init();
#if defined(ST7789_DRIVER)
    s_dispRot = nvsGetInt("disp_rot", 1);
    if (s_dispRot != 1 && s_dispRot != 3) s_dispRot = 1;
    s_dispInv = nvsGetInt("disp_inv", 0) != 0;
    applyOrientation();
#elif CYD_USB_VERSION==2
    s_madctl=(uint8_t)nvsGetInt("madctl",0x80); applyOrientation();
#else
    tft.setRotation(1);
#endif
    disp->fillScreen(COL_BG);
    blInit();
    initSprites();

    touchSPI.begin(TOUCH_SCLK,TOUCH_MISO,TOUCH_MOSI,TOUCH_CS);
    ts.begin(touchSPI);
#if CYD_USB_VERSION==2
    { Preferences p; p.begin("cyd-chess",true);
        int rot=p.getInt("touch_rot",-1);
        if (rot<0) { int oc=p.getInt("touch_cal",0); if(!oc) oc=p.getInt("touch_flip",1); rot=oc?2:0; }
        s_touchRotation=rot; p.end(); }
    ts.setRotation(s_touchRotation);
#else
    ts.setRotation(0);
#endif

    if (!hasSavedGame) {
        g_board.setStartPos();
        g_gameOver = false;
        g_gameResult = RESULT_NONE;
        g_endReason = END_NONE;
        g_whiteTimeMs = CLOCK_INIT_MS[g_clockMode];
        g_blackTimeMs = CLOCK_INIT_MS[g_clockMode];
        showSplash();
        delay(1500);
    }

    g_posHashCount = 0;
    recordCurrentHash();
    updateCheckKingSq();
    g_evalRatio = computeTargetEvalRatio();
    g_lastClockTick = millis();

    redrawAll();
    if (g_gameOver) {
        g_endModal = true;
        drawEndModal();
    }

    Serial.println("CYD-Chess Pro ready");
    debugBoard();

    if (!g_twoPlayer && !g_gameOver && g_board.state.sideToMove != g_playerSide) {
        g_aiPending = true;
        g_aiPendingTime = millis() + AI_THINK_DELAY;
        ledUpdateState();
    }
}

// ── Loop ─────────────────────────────────────────────────────────────────
void loop() {
    // ── Serial commands ───────────────────────────────────────────
    if (Serial.available()) {
        int cmd=Serial.read();
        if (cmd=='R'||cmd=='r') Serial.println("READY");
        else if (cmd=='S'||cmd=='s') handleSerialCapture();
        else if (cmd>='0'&&cmd<='9') redrawAll();
        else if (cmd=='D'||cmd=='d') debugBoard();
        else if (cmd=='H'||cmd=='h') triggerHint();
        else if (cmd=='L'||cmd=='l') {
            g_difficulty = (g_difficulty + 1) % 3;
            engineSetDifficulty(g_difficulty);
            saveSettings();
            Serial.print("DIFF:"); Serial.println(g_difficulty);
            if (!g_inConfig && !g_promoPending && !g_endModal) drawLvlButton();
        }
        else if (cmd=='Q'||cmd=='q') {
            int rot=(touchGetRotation()+1)%4; touchSetRotation(rot);
            Serial.print("Touch rot: "); Serial.println(rot);
        }
#if defined(ST7789_DRIVER)
        else if (cmd=='M'||cmd=='m') {
            s_dispRot = (s_dispRot == 1) ? 3 : 1;
            nvsPutInt("disp_rot", s_dispRot);
            applyOrientation(); Serial.print("DISP_ROT:"); Serial.println(s_dispRot); redrawAll();
        }
        else if (cmd=='I'||cmd=='i') {
            s_dispInv = !s_dispInv;
            nvsPutInt("disp_inv", s_dispInv ? 1 : 0);
            applyOrientation(); Serial.print("DISP_INV:"); Serial.println(s_dispInv ? 1 : 0); redrawAll();
        }
        else if (cmd=='T'||cmd=='t') {
            int rot=(touchGetRotation()+1)%4; touchSetRotation(rot);
            nvsPutInt("touch_cal",1); Serial.print("TOUCH_ROT:"); Serial.println(rot);
        }
#endif
    }

    // Expire NEW-game confirmation after 3s
    if (g_newConfirmUntil > 0 && millis() >= g_newConfirmUntil) {
        g_newConfirmUntil = 0;
        if (!g_inConfig && !g_promoPending && !g_endModal) drawNewButton();
    }

    tickClock();
    blCheckAutoDim();
    pollTouch();

    // ── Modal overlays first ──────────────────────────────────────
    if (g_inConfig) {
        handleConfigTouch();
        delay(25);
        return;
    }
    if (g_promoPending) {
        handlePromoTouch();
        delay(25);
        return;
    }
    if (g_endModal) {
        handleEndModalTouch();
        delay(25);
        return;
    }

    // ── Side-panel buttons (fresh finger-down with tactile flash) ─
    if (g_touchDownEdge) {
        if (hitPowerButton()) { goToSleep(); return; }

        if (hitNewGame()) {
            drawNewButton(true); delay(55);
            if (g_newConfirmUntil > 0 && millis() < g_newConfirmUntil) {
                startNewGame();
            } else {
                g_newConfirmUntil = millis() + 3000;
                sfxSelect();
                drawNewButton(false);
            }
            delay(100);
            return;
        }

        if (g_newConfirmUntil > 0) {
            g_newConfirmUntil = 0;
            drawNewButton();
        }

        if (hitStatus() && g_gameOver) {
            g_endModal = true;
            sfxSelect();
            drawEndModal();
            delay(140);
            return;
        }

        if (hitHintBtn()) {
            triggerHint();
            delay(120);
            return;
        }

        if (hitLvlBtn()) {
            drawLvlButton(true); delay(55);
            if (g_twoPlayer) {
                g_inConfig = true;
                sfxSelect();
                drawConfigMenu();
            } else {
                g_difficulty = (g_difficulty + 1) % 3;
                engineSetDifficulty(g_difficulty);
                saveSettings();
                sfxSelect();
                drawLvlButton(false);
            }
            delay(100);
            return;
        }

        if (hitCfgBtn()) {
            drawCfgButton(true); delay(55);
            g_inConfig = true;
            g_aiPending = false;
            sfxSelect();
            drawConfigMenu();
            delay(100);
            return;
        }

        if (hitThemeIcon()) {
            themeNext();
            applyAiColorChoice();
            sfxSelect();
            redrawAll();
            delay(160);
            return;
        }

        if (hitUndoButton()) {
            if (g_historyCount > 0) { performUndo(); Serial.println("Undo"); }
            delay(150);
            return;
        }
    }

    // ── Board taps — select / move ────────────────────────────────
    if (g_touchEvent == 1 && g_touchEventSq >= 0) {
        int sq = g_touchEventSq;
        int8_t p = g_board.state.squares[sq];
        int8_t activeSide = g_twoPlayer ? g_board.state.sideToMove : g_playerSide;

        if (!g_gameOver && (g_twoPlayer || g_board.state.sideToMove == g_playerSide)) {
            if (g_selected < 0) {
                if (p != 0 && (p * activeSide) > 0) {
                    selectPieceAt(sq);
                }
            } else if (sq == g_selected) {
                clearSelection();
            } else if (p != 0 && (p * activeSide) > 0) {
                clearSelection();
                selectPieceAt(sq);
            } else {
                bool legal = false;
                for (int i = 0; i < g_numLegal; i++) if (g_legalMoves[i].to == sq) { legal = true; break; }
                if (legal) {
                    handlePlayerMove(sq);
                } else {
                    clearSelection();
                }
            }
        }
    }

    checkThemeLongPress();

    // ── Deferred AI move ──────────────────────────────────────────
    if (!g_twoPlayer && g_aiPending && millis() > g_aiPendingTime) {
        g_aiPending = false;
        doAIMove();
    }

    delay(25);
}
