#ifndef TETRIS_UI_IVIEW_HPP
#define TETRIS_UI_IVIEW_HPP

#include "tetris/Engine.hpp"

namespace tetris::ui {

// Abstract presentation layer. Concrete views own the terminal lifecycle
// (init / teardown), read player input and render the game state. They
// drive the engine themselves via their main loop so each backend can
// pick the timing strategy that fits it best (e.g. callback-based event
// pumps for OpenTUI vs. polling for ncurses).
class IView {
public:
    virtual ~IView() = default;

    // Blocks until the player quits or the game ends. Returns true if
    // the player wants to play again, false if they want to quit.
    virtual bool run(Engine& engine) = 0;
};

}  // namespace tetris::ui

#endif  // TETRIS_UI_IVIEW_HPP
