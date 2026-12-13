#pragma once
#include "engine.hpp"
namespace serendipity {
// Exact port of the original Java PeSTO side-relative evaluator.
int pestoMaterialEval(const Board& board);
int pestoEvaluate(const Board& board);
}
