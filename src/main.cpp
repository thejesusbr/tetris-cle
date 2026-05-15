// Tetris Command Line Edition -- bootstrap
//
// This file is intentionally tiny. It wires the pieces together:
//   - tetris::Engine          : pure gameplay logic (no I/O)
//   - tetris::ui::NcursesView : current terminal frontend
//
// Future frontends (e.g. OpenTUI) can be swapped in by replacing the
// concrete view created here without touching the engine.

#include <cstdint>
#include <iostream>
#include <random>

#include "tetris/Engine.hpp"
#include "tetris/ui/NcursesView.hpp"

int main(int /*argc*/, char** /*argv*/) {
    std::random_device rd;
    const uint64_t seed = (static_cast<uint64_t>(rd()) << 32) | rd();

    tetris::Engine engine(seed);

    // RAII: the view owns the terminal lifecycle. Note the explicit scope
    // so that endwin() runs before we print the final score to stdout.
    uint32_t finalScore = 0;
    {
        tetris::ui::NcursesView view;
        finalScore = view.run(engine).score;
    }

    std::cout << "###################################" << std::endl;
    std::cout << "  Game over... Score: " << finalScore << std::endl;
    std::cout << "###################################" << std::endl;
    return 0;
}
