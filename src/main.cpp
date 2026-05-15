// Tetris Command Line Edition -- bootstrap
//
// This file is intentionally tiny. It wires the pieces together:
//   - tetris::Engine          : pure gameplay logic (no I/O)
//   - tetris::ui::OpenTuiView : terminal frontend backed by OpenTUI
//
// Additional frontends can be added by providing another IView
// implementation and switching the type instantiated below.

#include <cstdint>
#include <iostream>
#include <random>

#include "tetris/Engine.hpp"
#include "tetris/ui/OpenTuiView.hpp"

int main(int /*argc*/, char** /*argv*/) {
    std::random_device rd;
    const uint64_t seed = (static_cast<uint64_t>(rd()) << 32) | rd();

    tetris::Engine engine(seed);

    // RAII: the view owns the terminal lifecycle. The explicit scope
    // makes sure the view's destructor (which restores the terminal)
    // runs before we print the final score to stdout.
    uint32_t finalScore = 0;
    {
        tetris::ui::OpenTuiView view;
        finalScore = view.run(engine).score;
    }

    std::cout << "###################################" << std::endl;
    std::cout << "  Game over... Score: " << finalScore << std::endl;
    std::cout << "###################################" << std::endl;
    return 0;
}
