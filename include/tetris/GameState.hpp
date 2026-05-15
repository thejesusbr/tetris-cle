#ifndef TETRIS_GAMESTATE_HPP
#define TETRIS_GAMESTATE_HPP

#include <cstdint>
#include <vector>

#include "tetris/Field.hpp"

namespace tetris {

// Plain snapshot of everything the view needs to render the game. The
// engine owns the canonical state and exposes it as a const reference.
struct GameState {
    // Playfield (includes borders and locked pieces). Cells that are part
    // of a line being flashed for the clear animation hold `kCellFlash`.
    Field field;

    // Active piece
    int currentPiece  = 0;
    int nextPiece     = 0;
    int rotation      = 0;
    int posX          = 0;
    int posY          = 0;

    // Score & specials
    uint32_t score    = 0;
    uint8_t  special  = 0;  // available "swap" charges, capped at 3

    // Run-state flags
    bool paused       = false;
    bool gameOver     = false;

    // Line-clear animation. When `lineFlashRemaining > 0` the engine is
    // displaying the cells marked with `kCellFlash` and pausing piece
    // logic; once the timer hits 0 the lines are cleared and gravity
    // resumes. This replaces the original blocking sleep_for(400ms).
    std::vector<int> flashingLines;
    float lineFlashRemaining = 0.0f;
};

}  // namespace tetris

#endif  // TETRIS_GAMESTATE_HPP
