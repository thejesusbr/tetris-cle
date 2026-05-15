#include "tetris/ui/NcursesView.hpp"

#include <chrono>
#include <cmath>
#include <locale.h>
#include <ncurses.h>
#include <thread>

#include "tetris/Tetromino.hpp"

// Color pair ids used by this view only.
#define PIECE_COLOR 1
#define PAUSE_COLOR 2

#define wset_color(scr, color)   wattron(scr,  COLOR_PAIR(color))
#define wunset_color(scr, color) wattroff(scr, COLOR_PAIR(color))

namespace tetris::ui {

namespace {

// Helper: create a boxed ncurses window of the given size at (starty, startx).
WINDOW* createBoxedWindow(int height, int width, int starty, int startx) {
    WINDOW* w = newwin(height, width, starty, startx);
    box(w, 0, 0);
    wrefresh(w);
    return w;
}

// Translate a raw ncurses key code into an engine-level Action.
Action keyToAction(int ch) {
    switch (ch) {
        case 'p': case 'P': return Action::Pause;
        case 'q': case 'Q': return Action::Quit;
        case KEY_LEFT:      return Action::Left;
        case KEY_RIGHT:     return Action::Right;
        case KEY_DOWN:      return Action::Down;
        case 'z': case 'Z': return Action::Rotate;
        case ' ':           return Action::Special;
        default:            return Action::None;
    }
}

}  // namespace

NcursesView::NcursesView() {
    // Locale must be set before initscr() to render unicode glyphs (ACS_*
    // arrows in particular) correctly when using ncursesw.
    setlocale(LC_ALL, "");

    initscr();
    curs_set(0);
    noecho();
    cbreak();
    keypad(stdscr, TRUE);
    timeout(0);              // non-blocking getch()
    start_color();
    init_pair(PIECE_COLOR, COLOR_BLACK,  COLOR_WHITE);
    init_pair(PAUSE_COLOR, COLOR_YELLOW, COLOR_BLUE);
    refresh();

    const int initY = 5;
    const int initX = (getmaxx(stdscr) - screenWidth_) >> 1;

    screen_ = createBoxedWindow(screenHeight_, screenWidth_, initY, initX);
    mvwprintw(screen_, 0, 7, "TETRIS Command Line Edition");
    mvwaddch(screen_,  screenHeight_ - 3, 2, ACS_LARROW);
    mvwaddch(screen_,  screenHeight_ - 3, 4, ACS_DARROW);
    mvwaddch(screen_,  screenHeight_ - 3, 6, ACS_RARROW);
    mvwprintw(screen_, screenHeight_ - 3, 8, "to move, z to rotate, p to pause,");
    mvwprintw(screen_, screenHeight_ - 2, 2, "space to use special, q to quit.");

    scoreScreen_ = createBoxedWindow(3, 12, 2 + initY, 17 + initX);
    mvwprintw(scoreScreen_, 0, 1, "Score");
    mvwprintw(scoreScreen_, 1, 10, "0");

    nextPieceScreen_ = createBoxedWindow(7, 8, 5 + initY, 17 + initX);
    mvwprintw(nextPieceScreen_, 0, 1, "Next");

    specialScreen_ = createBoxedWindow(3, 9, 5 + initY, 26 + initX);
    mvwprintw(specialScreen_, 0, 1, "Special");
}

NcursesView::~NcursesView() {
    if (specialScreen_)   delwin(specialScreen_);
    if (nextPieceScreen_) delwin(nextPieceScreen_);
    if (scoreScreen_)     delwin(scoreScreen_);
    if (screen_)          delwin(screen_);
    if (!isendwin()) {
        refresh();
        endwin();
    }
}

const GameState& NcursesView::run(Engine& engine) {
    using clock = std::chrono::steady_clock;
    const auto targetFrame = std::chrono::milliseconds(16);
    auto previous = clock::now();

    while (!engine.state().gameOver) {
        const auto frameStart = clock::now();
        const float dt =
            std::chrono::duration<float>(frameStart - previous).count();
        previous = frameStart;

        // INPUT: drain ncurses' buffered keys this frame
        int ch;
        while ((ch = getch()) != ERR) {
            const Action a = keyToAction(ch);
            if (a != Action::None) engine.applyInput(a);
        }
        // Edge-trigger release (so held keys don't auto-repeat Rotate/Pause)
        engine.applyInput(Action::None);

        // GAME LOGIC
        engine.update(dt);

        // RENDER
        render(engine.state());

        // Frame pacing (CPU throttle only; gameplay is delta-time driven)
        const auto elapsed = clock::now() - frameStart;
        if (elapsed < targetFrame) {
            std::this_thread::sleep_for(targetFrame - elapsed);
        }
    }

    return engine.state();
}

void NcursesView::render(const GameState& s) {
    const int W = s.field.width();
    const int H = s.field.height();

    // Field
    for (int x = 0; x < W; ++x) {
        for (int y = 0; y < H; ++y) {
            const int i = s.field.at(x, y);
            const bool colored = (i > 0 && i < 8);
            if (colored) wset_color(screen_, PIECE_COLOR);
            mvwprintw(screen_, y + 2, x + 2, "%c", " ABCDEFG=#"[i]);
            if (colored) wunset_color(screen_, PIECE_COLOR);
        }
    }

    // Active piece (hidden while the line-flash animation is running)
    if (s.lineFlashRemaining <= 0.0f) {
        wset_color(screen_, PIECE_COLOR);
        for (int px = 0; px < 4; ++px) {
            for (int py = 0; py < 4; ++py) {
                if (kTetrominoes[s.currentPiece]
                                [Rotate(px, py, s.rotation)] == 'X') {
                    mvwprintw(screen_, s.posY + py + 2, s.posX + px + 2,
                              "%c", s.currentPiece + 65);
                }
            }
        }
        wunset_color(screen_, PIECE_COLOR);
    }

    // Next piece preview
    for (int px = 0; px < 4; ++px) {
        for (int py = 0; py < 4; ++py) {
            if (kTetrominoes[s.nextPiece][Rotate(px, py, 0)] == 'X') {
                wset_color(nextPieceScreen_, PIECE_COLOR);
                mvwprintw(nextPieceScreen_, py + 2, px + 2, "%c", s.nextPiece + 65);
                wunset_color(nextPieceScreen_, PIECE_COLOR);
            } else {
                mvwprintw(nextPieceScreen_, py + 2, px + 2, "%c", ' ');
            }
        }
    }

    // Score (right-aligned, always at least 1 digit)
    const int digits =
        s.score > 0 ? static_cast<int>(std::log10(s.score)) + 1 : 1;
    mvwprintw(scoreScreen_, 1, 11 - digits, "%u",
              static_cast<unsigned>(s.score));

    // Specials (up to 3 stars)
    mvwprintw(specialScreen_, 1, 1, "       ");
    for (uint8_t i = 0; i < s.special; ++i) {
        mvwaddch(specialScreen_, 1, 6 - 2 * i, '*');
    }

    // Pause overlay
    if (s.paused) {
        wset_color(screen_, PAUSE_COLOR);
        mvwprintw(screen_, screenHeight_ / 2, 3, " PAUSED!! ");
        wunset_color(screen_, PAUSE_COLOR);
    }

    wrefresh(screen_);
    wrefresh(scoreScreen_);
    wrefresh(nextPieceScreen_);
    wrefresh(specialScreen_);
}

}  // namespace tetris::ui
