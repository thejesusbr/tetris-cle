// Tetris Command Line Edition -- bootstrap
//
// This file wires the pieces together:
//   - tetris::Engine          : pure gameplay logic (no I/O)
//   - tetris::ui::IView       : abstract presentation layer
//
// The view can be selected at runtime so both frontends remain easy to
// exercise while the OpenTUI migration is stabilizing:
//
//   ./tetris-cle               # default: OpenTUI
//   ./tetris-cle --ncurses     # legacy ncurses frontend
//
// Once OpenTUI is the established frontend, ncurses (and the flag) can
// be removed in a follow-up commit.

#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <random>

#include "tetris/Engine.hpp"
#include "tetris/ui/IView.hpp"
#include "tetris/ui/NcursesView.hpp"
#include "tetris/ui/OpenTuiView.hpp"

namespace {

enum class Frontend { OpenTui, Ncurses };

Frontend parseFrontend(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--ncurses") == 0) return Frontend::Ncurses;
        if (std::strcmp(argv[i], "--opentui") == 0) return Frontend::OpenTui;
    }
    return Frontend::OpenTui;
}

}  // namespace

int main(int argc, char** argv) {
    const Frontend frontend = parseFrontend(argc, argv);

    std::random_device rd;
    const uint64_t seed = (static_cast<uint64_t>(rd()) << 32) | rd();

    tetris::Engine engine(seed);

    // RAII: the view owns the terminal lifecycle. The explicit scope
    // makes sure the view's destructor (which restores the terminal)
    // runs before we print the final score to stdout.
    uint32_t finalScore = 0;
    {
        std::unique_ptr<tetris::ui::IView> view;
        if (frontend == Frontend::Ncurses) {
            view = std::make_unique<tetris::ui::NcursesView>();
        } else {
            view = std::make_unique<tetris::ui::OpenTuiView>();
        }
        finalScore = view->run(engine).score;
    }

    std::cout << "###################################" << std::endl;
    std::cout << "  Game over... Score: " << finalScore << std::endl;
    std::cout << "###################################" << std::endl;
    return 0;
}
