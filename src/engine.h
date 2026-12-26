#pragma once
#include "board.h"

// ── Engine configuration ─────────────────────────────────────────────────
#define ENGINE_MAX_DEPTH    3      // max main search depth (HARD = 3-ply + quiescence)
#define ENGINE_MAX_PLY      8      // max total ply including quiescence
#define INF                 30000  // "infinite" score

// ── Difficulty levels ────────────────────────────────────────────────────
#define DIFF_EASY           0      // 1-ply + random noise
#define DIFF_MED            1      // 2-ply + small tie-break noise
#define DIFF_HARD           2      // 3-ply + quiescence search

typedef void (*EngineProgressCb)(int tick);

void engineSetDifficulty(int diff);
int  engineGetDifficulty();

// Find the best move for the current side to move (uses opening book when applicable).
bool engineThink(const Board &board, Move &bestMove, EngineProgressCb progressCb = nullptr);

// Fast tactical hint for the human player (2-ply, deterministic + opening book).
bool engineHint(const Board &board, Move &hintMove);

// Static position evaluation (centipawns from white's perspective).
// Positive = white advantage, negative = black advantage.
int engineEvaluate(const Board &board);
