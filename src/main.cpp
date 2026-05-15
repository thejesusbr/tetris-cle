// Tetris Command Line Edition
//
// This translation unit still drives the game with ncurses, but the
// rendering and input handling are kept as thin as possible: gameplay
// logic now lives in `tetris::Engine`, and the loop advances the
// simulation with a real-time delta (seconds) instead of a fixed-tick
// counter. The previous blocking `sleep_for(400 ms)` for the line clear
// animation is also gone; the engine handles it via `lineFlashRemaining`.

#include <chrono>
#include <cmath>
#include <iostream>
#include <locale.h>
#include <ncurses.h>
#include <random>
#include <thread>

#include "tetris/Engine.hpp"
#include "tetris/GameState.hpp"
#include "tetris/Input.hpp"
#include "tetris/Tetromino.hpp"

// MACROS
// =============================================================================

// Named colors
#define PIECE_COLOR 1
#define PAUSE_COLOR 2

// A shortcut to set and unset colors to a screen
#define wset_color(scr, color)   wattron(scr, COLOR_PAIR(color))
#define wunset_color(scr, color) wattroff(scr, COLOR_PAIR(color))

namespace {

constexpr int kScreenWidth  = 42;
constexpr int kScreenHeight = 23;

// Helper function to create a boxed window using ncurses.
WINDOW* createBoxedWindow(int height, int width, int starty, int startx) {
    WINDOW* w = newwin(height, width, starty, startx);
    box(w, 0, 0);
    wrefresh(w);
    return w;
}

// Translates a raw ncurses key code into an engine-level Action.
tetris::Action keyToAction(int ch) {
    switch (ch) {
        case 'p': case 'P': return tetris::Action::Pause;
        case 'q': case 'Q': return tetris::Action::Quit;
        case KEY_LEFT:      return tetris::Action::Left;
        case KEY_RIGHT:     return tetris::Action::Right;
        case KEY_DOWN:      return tetris::Action::Down;
        case 'z': case 'Z': return tetris::Action::Rotate;
        case ' ':           return tetris::Action::Special;
        default:            return tetris::Action::None;
    }
}

// Renders a full frame of the game state to the four ncurses windows.
void render(const tetris::GameState& s,
            WINDOW* screen,
            WINDOW* scoreScreen,
            WINDOW* nextPieceScreen,
            WINDOW* specialScreen) {
    const int W = s.field.width();
    const int H = s.field.height();

    // Field
    for (int x = 0; x < W; ++x) {
        for (int y = 0; y < H; ++y) {
            const int i = s.field.at(x, y);
            const bool colored = (i > 0 && i < 8);
            if (colored) wset_color(screen, PIECE_COLOR);
            mvwprintw(screen, y + 2, x + 2, "%c", " ABCDEFG=#"[i]);
            if (colored) wunset_color(screen, PIECE_COLOR);
        }
    }

    // Active piece (only drawn while gravity is active; during the
    // line-flash animation the engine "freezes" it because flashingLines
    // already contains the relevant rows)
    if (s.lineFlashRemaining <= 0.0f) {
        wset_color(screen, PIECE_COLOR);
        for (int px = 0; px < 4; ++px) {
            for (int py = 0; py < 4; ++py) {
                if (tetris::kTetrominoes[s.currentPiece]
                                        [tetris::Rotate(px, py, s.rotation)] == 'X') {
                    mvwprintw(screen, s.posY + py + 2, s.posX + px + 2,
                              "%c", s.currentPiece + 65);
                }
            }
        }
        wunset_color(screen, PIECE_COLOR);
    }

    // Next piece preview
    for (int px = 0; px < 4; ++px) {
        for (int py = 0; py < 4; ++py) {
            if (tetris::kTetrominoes[s.nextPiece][tetris::Rotate(px, py, 0)] == 'X') {
                wset_color(nextPieceScreen, PIECE_COLOR);
                mvwprintw(nextPieceScreen, py + 2, px + 2, "%c", s.nextPiece + 65);
                wunset_color(nextPieceScreen, PIECE_COLOR);
            } else {
                mvwprintw(nextPieceScreen, py + 2, px + 2, "%c", ' ');
            }
        }
    }

    // Score (right-aligned)
    const int digits = s.score > 0 ? static_cast<int>(std::log10(s.score)) + 1 : 1;
    mvwprintw(scoreScreen, 1, 11 - digits, "%u",
              static_cast<unsigned>(s.score));

    // Specials (up to 3 stars, padded with spaces)
    mvwprintw(specialScreen, 1, 1, "       ");
    for (uint8_t i = 0; i < s.special; ++i) {
        mvwaddch(specialScreen, 1, 6 - 2 * i, '*');
    }

    // Paused overlay
    if (s.paused) {
        wset_color(screen, PAUSE_COLOR);
        mvwprintw(screen, kScreenHeight / 2, 3, " PAUSED!! ");
        wunset_color(screen, PAUSE_COLOR);
    }

    wrefresh(screen);
    wrefresh(scoreScreen);
    wrefresh(nextPieceScreen);
    wrefresh(specialScreen);
}

}  // namespace

int main(int /*argc*/, char** /*argv*/) {
    // Initializing locale for using unicode chars
    setlocale(LC_ALL, "");

    // Ncurses mode initialization
    initscr();
    curs_set(0);
    noecho();
    cbreak();
    keypad(stdscr, TRUE);
    timeout(0);              // getch() in non-blocking mode
    start_color();
    init_pair(PIECE_COLOR, COLOR_BLACK, COLOR_WHITE);
    init_pair(PAUSE_COLOR, COLOR_YELLOW, COLOR_BLUE);
    refresh();

    const int initY = 5;
    const int initX = (getmaxx(stdscr) - kScreenWidth) >> 1;

    // Main screen + help text
    WINDOW* screen = createBoxedWindow(kScreenHeight, kScreenWidth, initY, initX);
    mvwprintw(screen, 0, 7, "TETRIS Command Line Edition");
    mvwaddch(screen,  kScreenHeight - 3, 2, ACS_LARROW);
    mvwaddch(screen,  kScreenHeight - 3, 4, ACS_DARROW);
    mvwaddch(screen,  kScreenHeight - 3, 6, ACS_RARROW);
    mvwprintw(screen, kScreenHeight - 3, 8, "to move, z to rotate, p to pause,");
    mvwprintw(screen, kScreenHeight - 2, 2, "space to use special, q to quit.");

    // Side panels
    WINDOW* scoreScreen     = createBoxedWindow(3, 12, 2 + initY, 17 + initX);
    mvwprintw(scoreScreen, 0, 1, "Score");
    mvwprintw(scoreScreen, 1, 10, "0");

    WINDOW* nextPieceScreen = createBoxedWindow(7,  8, 5 + initY, 17 + initX);
    mvwprintw(nextPieceScreen, 0, 1, "Next");

    WINDOW* specialScreen   = createBoxedWindow(3,  9, 5 + initY, 26 + initX);
    mvwprintw(specialScreen, 0, 1, "Special");

    // Seed the engine from a non-deterministic source.
    std::random_device rd;
    const uint64_t seed = (static_cast<uint64_t>(rd()) << 32) | rd();
    tetris::Engine engine(seed);

    // GAME MAIN LOOP
    // =========================================================================
    //
    // The loop is now delta-time driven. We measure how long elapsed since
    // the previous frame and feed it to the engine, which advances the
    // simulation accordingly. The 16 ms sleep that's still here only
    // throttles the frame rate to ~60 FPS; it has no influence on game
    // speed -- you could remove it and the game would behave the same,
    // just spinning the CPU harder.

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
            const tetris::Action a = keyToAction(ch);
            if (a != tetris::Action::None) engine.applyInput(a);
        }
        // Edge-trigger release (so held keys don't repeat rotate/pause)
        engine.applyInput(tetris::Action::None);

        // GAME LOGIC
        engine.update(dt);

        // RENDER
        render(engine.state(), screen, scoreScreen, nextPieceScreen, specialScreen);

        // Frame pacing
        const auto elapsed = clock::now() - frameStart;
        if (elapsed < targetFrame) {
            std::this_thread::sleep_for(targetFrame - elapsed);
        }
    }

    // Game-over teardown
    delwin(scoreScreen);
    delwin(nextPieceScreen);
    delwin(specialScreen);
    delwin(screen);
    refresh();
    endwin();

    std::cout << "###################################" << std::endl;
    std::cout << "  Game over... Score: " << engine.state().score << std::endl;
    std::cout << "###################################" << std::endl;
    return 0;
}
