#include "engine.h"
#include <Arduino.h>
#include <string.h>

// ── Difficulty state ─────────────────────────────────────────────────────
static int s_difficulty = DIFF_MED;

void engineSetDifficulty(int diff) {
    if (diff < DIFF_EASY) diff = DIFF_EASY;
    if (diff > DIFF_HARD) diff = DIFF_HARD;
    s_difficulty = diff;
}

int engineGetDifficulty() {
    return s_difficulty;
}

// ── Material values (centipawns) ─────────────────────────────────────────
static const int MAT_VAL[] = {0, 100, 320, 330, 500, 900, 20000};

// ── Piece-square tables (from white's perspective, rank 0 = bottom) ─────
static const int8_t PST_PAWN[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
     5, 10, 10,-10,-10, 10, 10,  5,
     5, -5,-10,  0,  0,-10, -5,  5,
     0,  0,  0, 20, 20,  0,  0,  0,
     5,  5, 10, 25, 25, 10,  5,  5,
    10, 10, 20, 30, 30, 20, 10, 10,
    20, 20, 30, 40, 40, 30, 20, 20,
     0,  0,  0,  0,  0,  0,  0,  0,
};

static const int8_t PST_KNIGHT[64] = {
   -20,-10,-10,-10,-10,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,
   -10,  0, 10, 15, 15, 10,  0,-10,
   -10,  0, 10, 15, 15, 10,  0,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,
   -10,  0,  0,  5,  5,  0,  0,-10,
   -20,-10,-10,-10,-10,-10,-10,-20,
};

static const int8_t PST_BISHOP[64] = {
   -10,-10,-10,-10,-10,-10,-10,-10,
   -10,  5,  0,  0,  0,  0,  5,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,
   -10,  0, 10, 15, 15, 10,  0,-10,
   -10,  0,  5, 10, 10,  5,  0,-10,
   -10,  5,  5,  5,  5,  5,  5,-10,
   -10, 10,  0,  0,  0,  0, 10,-10,
   -10,-10,-20,-10,-10,-20,-10,-10,
};

static const int8_t PST_ROOK[64] = {
     0,  0,  0,  5,  5,  0,  0,  0,
    10, 10, 10, 10, 10, 10, 10, 10,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
     5, 10, 10, 10, 10, 10, 10,  5,
     0,  0,  0,  0,  0,  0,  0,  0,
};

static const int8_t PST_QUEEN[64] = {
    -5, -5, -5, -5, -5, -5, -5, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  5,  5,  5,  5,  0, -5,
    -5,  0,  5, 10, 10,  5,  0, -5,
    -5,  0,  5, 10, 10,  5,  0, -5,
    -5,  0,  5,  5,  5,  5,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5, -5, -5, -5, -5, -5, -5, -5,
};

static const int8_t PST_KING_EARLY[64] = {
    10, 20, 10,  0,  0, 10, 20, 10,
    10, 10,  0,  0,  0,  0, 10, 10,
   -10,-10,-10,-10,-10,-10,-10,-10,
   -20,-20,-20,-20,-20,-20,-20,-20,
   -30,-30,-30,-30,-30,-30,-30,-30,
   -40,-40,-40,-40,-40,-40,-40,-40,
   -40,-40,-40,-40,-40,-40,-40,-40,
   -40,-40,-40,-40,-40,-40,-40,-40,
};

static const int8_t PST_KING_END[64] = {
   -10, -5, -5, -5, -5, -5, -5,-10,
    -5,  0,  5,  5,  5,  5,  0, -5,
    -5,  5, 10, 10, 10, 10,  5, -5,
    -5,  5, 10, 15, 15, 10,  5, -5,
    -5,  5, 10, 15, 15, 10,  5, -5,
    -5,  5, 10, 10, 10, 10,  5, -5,
    -5,  0,  5,  5,  5,  5,  0, -5,
   -10, -5, -5, -5, -5, -5, -5,-10,
};

static const int8_t *PST_TABLES[] = {
    nullptr, PST_PAWN, PST_KNIGHT, PST_BISHOP, PST_ROOK, PST_QUEEN, nullptr
};

// ── Mini Opening Book (22 classic lines, transposition-aware via hash) ───
struct BookLine {
    uint8_t len;
    uint8_t moves[8][2]; // {fromSq, toSq}
};

#define BM(f1,r1,f2,r2) { (uint8_t)SQ((f1)-'a', (r1)-'1'), (uint8_t)SQ((f2)-'a', (r2)-'1') }

static const BookLine OPENING_BOOK[] = {
    // 1. Italian Game (Giuoco Piano)
    {6, { BM('e','2','e','4'), BM('e','7','e','5'), BM('g','1','f','3'), BM('b','8','c','6'), BM('f','1','c','4'), BM('f','8','c','5') }},
    // 2. Two Knights Defense
    {6, { BM('e','2','e','4'), BM('e','7','e','5'), BM('g','1','f','3'), BM('b','8','c','6'), BM('f','1','c','4'), BM('g','8','f','6') }},
    // 3. Ruy Lopez
    {8, { BM('e','2','e','4'), BM('e','7','e','5'), BM('g','1','f','3'), BM('b','8','c','6'), BM('f','1','b','5'), BM('a','7','a','6'), BM('b','5','a','4'), BM('g','8','f','6') }},
    // 4. Scotch Game
    {7, { BM('e','2','e','4'), BM('e','7','e','5'), BM('g','1','f','3'), BM('b','8','c','6'), BM('d','2','d','4'), BM('e','5','d','4'), BM('f','3','d','4') }},
    // 5. Petroff Defense
    {6, { BM('e','2','e','4'), BM('e','7','e','5'), BM('g','1','f','3'), BM('g','8','f','6'), BM('f','3','e','5'), BM('d','7','d','6') }},
    // 6. Sicilian Open
    {8, { BM('e','2','e','4'), BM('c','7','c','5'), BM('g','1','f','3'), BM('d','7','d','6'), BM('d','2','d','4'), BM('c','5','d','4'), BM('f','3','d','4'), BM('g','8','f','6') }},
    // 7. Sicilian Alapin
    {7, { BM('e','2','e','4'), BM('c','7','c','5'), BM('c','2','c','3'), BM('d','7','d','5'), BM('e','4','d','5'), BM('d','8','d','5'), BM('d','2','d','4') }},
    // 8. Sicilian Closed
    {8, { BM('e','2','e','4'), BM('c','7','c','5'), BM('b','1','c','3'), BM('b','8','c','6'), BM('g','2','g','3'), BM('g','7','g','6'), BM('f','1','g','2'), BM('f','8','g','7') }},
    // 9. French Classical
    {7, { BM('e','2','e','4'), BM('e','7','e','6'), BM('d','2','d','4'), BM('d','7','d','5'), BM('b','1','c','3'), BM('g','8','f','6'), BM('c','1','g','5') }},
    // 10. French Advance
    {8, { BM('e','2','e','4'), BM('e','7','e','6'), BM('d','2','d','4'), BM('d','7','d','5'), BM('e','4','e','5'), BM('c','7','c','5'), BM('c','2','c','3'), BM('b','8','c','6') }},
    // 11. Caro-Kann
    {8, { BM('e','2','e','4'), BM('c','7','c','6'), BM('d','2','d','4'), BM('d','7','d','5'), BM('b','1','c','3'), BM('d','5','e','4'), BM('c','3','e','4'), BM('c','8','f','5') }},
    // 12. Scandinavian
    {7, { BM('e','2','e','4'), BM('d','7','d','5'), BM('e','4','d','5'), BM('d','8','d','5'), BM('b','1','c','3'), BM('d','5','a','5'), BM('d','2','d','4') }},
    // 13. Pirc Defense
    {8, { BM('e','2','e','4'), BM('d','7','d','6'), BM('d','2','d','4'), BM('g','8','f','6'), BM('b','1','c','3'), BM('g','7','g','6'), BM('g','1','f','3'), BM('f','8','g','7') }},
    // 14. Queen's Gambit Declined
    {8, { BM('d','2','d','4'), BM('d','7','d','5'), BM('c','2','c','4'), BM('e','7','e','6'), BM('b','1','c','3'), BM('g','8','f','6'), BM('c','1','g','5'), BM('f','8','e','7') }},
    // 15. Slav Defense
    {8, { BM('d','2','d','4'), BM('d','7','d','5'), BM('c','2','c','4'), BM('c','7','c','6'), BM('g','1','f','3'), BM('g','8','f','6'), BM('b','1','c','3'), BM('d','5','c','4') }},
    // 16. London System
    {8, { BM('d','2','d','4'), BM('d','7','d','5'), BM('c','1','f','4'), BM('g','8','f','6'), BM('e','2','e','3'), BM('c','7','c','5'), BM('c','2','c','3'), BM('b','8','c','6') }},
    // 17. King's Indian Defense
    {8, { BM('d','2','d','4'), BM('g','8','f','6'), BM('c','2','c','4'), BM('g','7','g','6'), BM('b','1','c','3'), BM('f','8','g','7'), BM('e','2','e','4'), BM('d','7','d','6') }},
    // 18. Nimzo-Indian
    {8, { BM('d','2','d','4'), BM('g','8','f','6'), BM('c','2','c','4'), BM('e','7','e','6'), BM('b','1','c','3'), BM('f','8','b','4'), BM('e','2','e','3'), BM('e','8','g','8') }},
    // 19. Queen's Indian
    {8, { BM('d','2','d','4'), BM('g','8','f','6'), BM('c','2','c','4'), BM('e','7','e','6'), BM('g','1','f','3'), BM('b','7','b','6'), BM('g','2','g','3'), BM('c','8','b','7') }},
    // 20. English Reversed Sicilian
    {7, { BM('c','2','c','4'), BM('e','7','e','5'), BM('b','1','c','3'), BM('g','8','f','6'), BM('g','1','f','3'), BM('b','8','c','6'), BM('g','2','g','3') }},
    // 21. English Symmetrical
    {7, { BM('c','2','c','4'), BM('c','7','c','5'), BM('b','1','c','3'), BM('b','8','c','6'), BM('g','1','f','3'), BM('g','8','f','6'), BM('d','2','d','4') }},
    // 22. Reti Opening
    {7, { BM('g','1','f','3'), BM('d','7','d','5'), BM('c','2','c','4'), BM('e','7','e','6'), BM('g','2','g','3'), BM('g','8','f','6'), BM('f','1','g','2') }},
};

static const int BOOK_COUNT = (int)(sizeof(OPENING_BOOK) / sizeof(OPENING_BOOK[0]));

static bool lookupOpeningBook(const Board &board, Move &bookMove) {
    if (board.state.fullMoveNumber > 5) return false;
    uint32_t targetHash = board.positionHash();

    Move candidates[24];
    int nCand = 0;

    for (int i = 0; i < BOOK_COUNT && nCand < 24; i++) {
        Board sim;
        sim.setStartPos();
        for (int step = 0; step < OPENING_BOOK[i].len; step++) {
            if (sim.positionHash() == targetHash) {
                int from = OPENING_BOOK[i].moves[step][0];
                int to   = OPENING_BOOK[i].moves[step][1];
                // Find exact legal move matching (from, to)
                Move legal[256];
                int nl = board.genMoves(legal, 256);
                for (int k = 0; k < nl; k++) {
                    if (legal[k].from == from && legal[k].to == to) {
                        candidates[nCand++] = legal[k];
                        break;
                    }
                }
                break;
            }
            Move sm(OPENING_BOOK[i].moves[step][0], OPENING_BOOK[i].moves[step][1], 0,
                    sim.state.squares[OPENING_BOOK[i].moves[step][1]]);
            if (!sim.makeMove(sm)) break;
        }
    }

    if (nCand == 0) return false;
    bookMove = candidates[random(0, nCand)];
    return true;
}

// ── Evaluation ───────────────────────────────────────────────────────────
static int gamePhase(const BoardState &s) {
    int phase = 0;
    for (int sq = 0; sq < 64; sq++) {
        int8_t p = s.squares[sq];
        if (p == 0) continue;
        int8_t t = Board::pieceType(p);
        if (t == KNIGHT || t == BISHOP) phase += 1;
        else if (t == ROOK) phase += 2;
        else if (t == QUEEN) phase += 4;
    }
    return phase < 12 ? 0 : (phase > 24 ? 24 : phase);
}

static int pstValue(int8_t piece, int sq, int phase) {
    int8_t pt = Board::pieceType(piece);
    int idx = Board::isWhite(piece) ? sq : (63 - sq);
    if (pt == PAWN) return PST_PAWN[idx];
    if (pt == KING) return (phase > 0) ? PST_KING_EARLY[idx] : PST_KING_END[idx];
    const int8_t *tbl = PST_TABLES[pt];
    return tbl ? tbl[idx] : 0;
}

int engineEvaluate(const Board &board) {
    const BoardState &s = board.state;
    int phase = gamePhase(s);
    int score = 0;

    for (int sq = 0; sq < 64; sq++) {
        int8_t p = s.squares[sq];
        if (p == 0) continue;
        int8_t pt = Board::pieceType(p);
        int val = MAT_VAL[pt] + pstValue(p, sq, phase);
        if (p > 0) score += val;
        else       score -= val;
    }

    return score;
}

// ── Move ordering heuristic (MVV-LVA + promotion + center) ───────────────
static int moveScore(const Board &b, const Move &m) {
    int score = 0;
    if (m.captured != 0) {
        int victim   = MAT_VAL[Board::pieceType(m.captured)];
        int attacker = MAT_VAL[Board::pieceType(b.state.squares[m.from])];
        score += 10000 + victim * 10 - attacker;
    }
    if (m.promo != 0) {
        score += 8000 + MAT_VAL[m.promo];
    }
    int f = SQ_FILE(m.to), r = SQ_RANK(m.to);
    if (f >= 2 && f <= 5 && r >= 2 && r <= 5) score += 20;
    return score;
}

static void sortMoves(Move *moves, int *scores, int n) {
    for (int i = 1; i < n; i++) {
        Move tm = moves[i];
        int ts = scores[i];
        int j = i - 1;
        while (j >= 0 && scores[j] < ts) {
            moves[j + 1] = moves[j];
            scores[j + 1] = scores[j];
            j--;
        }
        moves[j + 1] = tm;
        scores[j + 1] = ts;
    }
}

// ── Per-ply static buffers (safe for deep recursion, low stack usage) ────
static Move             s_moves[ENGINE_MAX_PLY][256];
static int              s_scores[ENGINE_MAX_PLY][256];
static int              s_searchNodes  = 0;
static unsigned long    s_searchStart  = 0;
static unsigned long    s_lastProgress = 0;
static int              s_progressTick = 0;
static unsigned long    s_timeBudget   = 2500;
static bool             s_timeUp       = false;
static EngineProgressCb s_progressCb   = nullptr;

#define YIELD_EVERY_NODES 150

static inline void checkWatchdogAndTime() {
    if (++s_searchNodes >= YIELD_EVERY_NODES) {
        s_searchNodes = 0;
        yield();
        unsigned long now = millis();
        if (s_progressCb && (now - s_lastProgress) >= 180) {
            s_lastProgress = now;
            s_progressCb(++s_progressTick);
        }
        if (s_timeBudget > 0 && (now - s_searchStart) >= s_timeBudget) {
            s_timeUp = true;
        }
    }
}

// ── Quiescence search (captures & promotions only, used in HARD) ─────────
static int quiesce(Board &board, int qdepth, int alpha, int beta, int ply) {
    checkWatchdogAndTime();
    int standPat = engineEvaluate(board);
    if (s_timeUp || qdepth <= 0 || ply >= ENGINE_MAX_PLY) {
        return standPat;
    }

    bool maximizing = (board.state.sideToMove > 0);
    if (maximizing) {
        if (standPat >= beta) return beta;
        if (standPat > alpha) alpha = standPat;
    } else {
        if (standPat <= alpha) return alpha;
        if (standPat < beta) beta = standPat;
    }

    Move *mv = s_moves[ply];
    int  *sc = s_scores[ply];
    int nAll = board.genPseudoMoves(mv, 256);

    int n = 0;
    for (int i = 0; i < nAll; i++) {
        if (mv[i].captured != 0 || mv[i].promo != 0) {
            mv[n] = mv[i];
            sc[n] = moveScore(board, mv[n]);
            n++;
        }
    }
    if (n == 0) return standPat;
    sortMoves(mv, sc, n);

    if (maximizing) {
        for (int i = 0; i < n; i++) {
            BoardState prev = board.state;
            if (!board.makeMove(mv[i])) {
                memcpy(&board.state, &prev, sizeof(BoardState));
                continue;
            }
            int score = quiesce(board, qdepth - 1, alpha, beta, ply + 1);
            memcpy(&board.state, &prev, sizeof(BoardState));
            if (score >= beta) return beta;
            if (score > alpha) alpha = score;
            if (s_timeUp) break;
        }
        return alpha;
    } else {
        for (int i = 0; i < n; i++) {
            BoardState prev = board.state;
            if (!board.makeMove(mv[i])) {
                memcpy(&board.state, &prev, sizeof(BoardState));
                continue;
            }
            int score = quiesce(board, qdepth - 1, alpha, beta, ply + 1);
            memcpy(&board.state, &prev, sizeof(BoardState));
            if (score <= alpha) return alpha;
            if (score < beta) beta = score;
            if (s_timeUp) break;
        }
        return beta;
    }
}

// ── Alpha-beta search ────────────────────────────────────────────────────
static int alphaBeta(Board &board, int depth, int alpha, int beta, int ply, bool useQuiesce) {
    checkWatchdogAndTime();

    if (board.state.halfMoveClock >= 100) return 0;

    if (depth <= 0 || ply >= ENGINE_MAX_PLY) {
        if (useQuiesce && !s_timeUp) {
            return quiesce(board, 3, alpha, beta, ply);
        }
        return engineEvaluate(board);
    }

    Move *mv = s_moves[ply];
    int  *sc = s_scores[ply];
    int n = board.genPseudoMoves(mv, 256);

    for (int i = 0; i < n; i++) sc[i] = moveScore(board, mv[i]);
    sortMoves(mv, sc, n);

    bool maximizing = (board.state.sideToMove > 0);
    int legalCount = 0;

    if (maximizing) {
        int maxScore = -INF;
        for (int i = 0; i < n; i++) {
            BoardState prev = board.state;
            if (!board.makeMove(mv[i])) {
                memcpy(&board.state, &prev, sizeof(BoardState));
                continue;
            }
            legalCount++;
            int score = alphaBeta(board, depth - 1, alpha, beta, ply + 1, useQuiesce);
            memcpy(&board.state, &prev, sizeof(BoardState));
            if (score > maxScore) maxScore = score;
            if (score > alpha) alpha = score;
            if (alpha >= beta || s_timeUp) break;
        }
        if (legalCount == 0) {
            return board.inCheck() ? -(INF - ply) : 0;
        }
        return maxScore;
    } else {
        int minScore = INF;
        for (int i = 0; i < n; i++) {
            BoardState prev = board.state;
            if (!board.makeMove(mv[i])) {
                memcpy(&board.state, &prev, sizeof(BoardState));
                continue;
            }
            legalCount++;
            int score = alphaBeta(board, depth - 1, alpha, beta, ply + 1, useQuiesce);
            memcpy(&board.state, &prev, sizeof(BoardState));
            if (score < minScore) minScore = score;
            if (score < beta) beta = score;
            if (alpha >= beta || s_timeUp) break;
        }
        if (legalCount == 0) {
            return board.inCheck() ? (INF - ply) : 0;
        }
        return minScore;
    }
}

// ── Shared root search ───────────────────────────────────────────────────
static bool searchRoot(const Board &board, Move &bestMove, int depth, int noise,
                       bool useQuiesce, unsigned long budgetMs, bool allowBook,
                       EngineProgressCb progressCb) {
    if (allowBook && lookupOpeningBook(board, bestMove)) {
        Serial.println("ENGINE book hit");
        return true;
    }

    Move *rootMoves  = s_moves[0];
    int  *rootScores = s_scores[0];

    Board b = board;
    int n = b.genMoves(rootMoves, 256);
    if (n == 0) return false;

    s_searchNodes  = 0;
    s_searchStart  = millis();
    s_lastProgress = s_searchStart;
    s_progressTick = 0;
    s_timeBudget   = budgetMs;
    s_timeUp       = false;
    s_progressCb   = progressCb;

    for (int i = 0; i < n; i++) rootScores[i] = moveScore(b, rootMoves[i]);
    sortMoves(rootMoves, rootScores, n);

    bool maximizing = (board.state.sideToMove > 0);
    int bestScore = maximizing ? -INF : INF;
    int alpha = -INF;
    int beta  =  INF;
    bool found = false;

    for (int i = 0; i < n; i++) {
        Move cur = rootMoves[i];
        BoardState prev = b.state;
        if (!b.makeMove(cur)) {
            memcpy(&b.state, &prev, sizeof(BoardState));
            continue;
        }

        int score = alphaBeta(b, depth - 1, alpha, beta, 1, useQuiesce);
        memcpy(&b.state, &prev, sizeof(BoardState));

        if (found && s_timeUp) break;

        int evalScore = score;
        if (noise > 0 && score > -(INF - 100) && score < (INF - 100)) {
            evalScore += (int)random(-noise, noise + 1);
        }

        if (maximizing) {
            if (!found || evalScore > bestScore) {
                bestScore = evalScore;
                bestMove = cur;
                found = true;
            }
            if (score > alpha) alpha = score;
        } else {
            if (!found || evalScore < bestScore) {
                bestScore = evalScore;
                bestMove = cur;
                found = true;
            }
            if (score < beta) beta = score;
        }
    }

    s_progressCb = nullptr;
    Serial.printf("ENGINE diff=%d depth=%d ms=%lu score=%d\n",
                  s_difficulty, depth, millis() - s_searchStart, bestScore);
    return found;
}

bool engineThink(const Board &board, Move &bestMove, EngineProgressCb progressCb) {
    if (s_difficulty == DIFF_EASY) {
        bool book = (board.state.fullMoveNumber <= 2) && (random(0, 2) == 0);
        return searchRoot(board, bestMove, 1, 65, false, 1000, book, progressCb);
    }
    if (s_difficulty == DIFF_MED) {
        return searchRoot(board, bestMove, 2, 12, false, 1500, true, progressCb);
    }
    return searchRoot(board, bestMove, 3, 4, true, 2400, true, progressCb);
}

bool engineHint(const Board &board, Move &hintMove) {
    return searchRoot(board, hintMove, 2, 0, true, 1200, true, nullptr);
}
