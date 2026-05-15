#ifndef TETRIS_UI_NCURSES_VIEW_HPP
#define TETRIS_UI_NCURSES_VIEW_HPP

#include "tetris/ui/IView.hpp"

// Forward declaration of ncurses' opaque window type so this header
// doesn't pull <ncurses.h> into every translation unit that needs to
// know about the view.
struct _win_st;
typedef struct _win_st WINDOW;

namespace tetris::ui {

// ncurses-backed view. Owns the four windows (main playfield, score,
// next-piece preview, special charges) and runs a polling input loop at
// ~60 FPS, feeding the engine with delta-time on every frame.
class NcursesView : public IView {
public:
    NcursesView();
    ~NcursesView() override;

    NcursesView(const NcursesView&) = delete;
    NcursesView& operator=(const NcursesView&) = delete;

    const GameState& run(Engine& engine) override;

private:
    void render(const GameState& s);

    WINDOW* screen_           = nullptr;
    WINDOW* scoreScreen_      = nullptr;
    WINDOW* nextPieceScreen_  = nullptr;
    WINDOW* specialScreen_    = nullptr;

    int screenWidth_  = 42;
    int screenHeight_ = 23;
};

}  // namespace tetris::ui

#endif  // TETRIS_UI_NCURSES_VIEW_HPP
