#include "tetris/ui/OpenTuiView.hpp"

#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <thread>

#include "opentui_c.h"
#include "tetris/Tetromino.hpp"

namespace tetris::ui {

namespace {

// --------------------------------------------------------------------
// Color palette
// --------------------------------------------------------------------
//
// OpenTUI represents colors as 4 contiguous u16 channels: R, G, B, A.
// We keep a small table of named colors here for readability.

using Color = std::array<uint16_t, 4>;

constexpr uint16_t F = 65535;  // full intensity

constexpr Color kBlack       = {0,    0,    0,    F};
constexpr Color kWhite       = {F,    F,    F,    F};
constexpr Color kYellow      = {F,    F,    0,    F};
constexpr Color kBlue        = {0,    0,    F,    F};
constexpr Color kGray        = {25000, 25000, 25000, F};
constexpr Color kDarkGray    = {12000, 12000, 12000, F};
constexpr Color kBorderColor = {45000, 45000, 45000, F};

// --------------------------------------------------------------------
// Layout constants (mirror the original ncurses layout)
// --------------------------------------------------------------------
//
//  ┌── kScreen ───────────────────────────────┐
//  │ TETRIS Command Line Edition              │
//  │ ┌───── field (12x18) ─┐ ┌── score ─┐     │
//  │ │                     │ │          │     │
//  │ │   ...               │ └──────────┘     │
//  │ │                     │ ┌── next ─┐┌spec┐│
//  │ │                     │ │         ││    ││
//  │ │                     │ └─────────┘└────┘│
//  │ └─────────────────────┘                  │
//  │ ← ↓ → to move, z to rotate, p to pause   │
//  │ space to use special, q to quit.         │
//  └──────────────────────────────────────────┘

constexpr int kScreenWidth  = 42;
constexpr int kScreenHeight = 23;

// Position of the field (top-left, inside the screen)
constexpr int kFieldX = 2;
constexpr int kFieldY = 2;

// Side panel positions
constexpr int kScoreX     = 17;
constexpr int kScoreY     = 2;
constexpr int kScoreW     = 12;
constexpr int kScoreH     = 3;

constexpr int kNextX = 17;
constexpr int kNextY = 5;
constexpr int kNextW = 8;
constexpr int kNextH = 7;

constexpr int kSpecialX = 26;
constexpr int kSpecialY = 5;
constexpr int kSpecialW = 9;
constexpr int kSpecialH = 3;

// Box drawing characters used by bufferDrawBox. The order must match
// the upstream OpenTUI conventions (TL, TR, BL, BR, H, V, T-junctions
// and crosses are also accepted in extended form but we only need the
// 8-char light-line set).
constexpr std::array<uint32_t, 8> kLightBox = {
    U'\u250C', U'\u2510', U'\u2514', U'\u2518',  // corners
    U'\u2500', U'\u2502',                        // horizontal, vertical
    U'\u251C', U'\u2524',                        // t-junctions (filler)
};

// Bit-packed options for bufferDrawBox:
//   bit 0: draw left, bit 1: draw bottom, bit 2: draw right, bit 3: draw top
//   bit 4: fill interior with background
constexpr uint32_t kAllSidesAndFill = 0b11111;

// --------------------------------------------------------------------
// Tiny helpers
// --------------------------------------------------------------------

inline void drawText(OpenTuiBuffer* buf, int x, int y, const char* text,
                     const Color& fg, const Color* bg = nullptr) {
    bufferDrawText(buf,
                   reinterpret_cast<const uint8_t*>(text),
                   std::strlen(text),
                   static_cast<uint32_t>(x),
                   static_cast<uint32_t>(y),
                   fg.data(),
                   bg ? bg->data() : nullptr,
                   0u);
}

inline void drawBox(OpenTuiBuffer* buf, int x, int y, int w, int h,
                    const Color& border, const Color& bg,
                    const char* title = nullptr) {
    const size_t titleLen = title ? std::strlen(title) : 0u;
    bufferDrawBox(buf,
                  x, y,
                  static_cast<uint32_t>(w),
                  static_cast<uint32_t>(h),
                  kLightBox.data(),
                  kAllSidesAndFill,
                  border.data(),
                  bg.data(),
                  reinterpret_cast<const uint8_t*>(title),
                  static_cast<uint32_t>(titleLen),
                  nullptr, 0);
}

// --------------------------------------------------------------------
// Input parsing
// --------------------------------------------------------------------
//
// Tetris only needs a tiny subset of terminal keys:
//   - Arrow keys (left/right/down) which arrive as CSI sequences:
//       ESC '[' 'A'/'B'/'C'/'D'
//   - Plain ASCII: 'p', 'q', 'z', ' '
//
// We read all available bytes at the start of each frame and feed
// recognized keys to the engine. Anything we don't recognize is
// silently dropped, matching ncurses' behavior with timeout(0).

Action translateAscii(uint8_t c) {
    switch (c) {
        case 'p': case 'P': return Action::Pause;
        case 'q': case 'Q': return Action::Quit;
        case 'z': case 'Z': return Action::Rotate;
        case ' ':           return Action::Special;
        default:            return Action::None;
    }
}

// Returns the consumed byte count, or 0 if `buf` does not begin with a
// CSI arrow key. On success `out` is set to the corresponding Action
// (or Action::None for "recognized but irrelevant" sequences).
size_t parseCsi(const uint8_t* buf, size_t len, Action& out) {
    if (len < 3 || buf[0] != 0x1b || buf[1] != '[') return 0;
    switch (buf[2]) {
        case 'A': out = Action::None;  return 3;  // Up: not used in this game
        case 'B': out = Action::Down;  return 3;
        case 'C': out = Action::Right; return 3;
        case 'D': out = Action::Left;  return 3;
        default:  return 0;  // unknown CSI; let caller skip 1 byte and retry
    }
}

}  // namespace

// --------------------------------------------------------------------
// Construction / destruction
// --------------------------------------------------------------------

OpenTuiView::OpenTuiView() {
    // ----- 1. stdin into raw, non-blocking mode -----
    static_assert(sizeof(termios) <= sizeof(savedTermios_),
                  "savedTermios_ buffer too small for struct termios");

    termios orig{};
    if (tcgetattr(STDIN_FILENO, &orig) == 0) {
        std::memcpy(savedTermios_, &orig, sizeof(orig));
        stdinModified_ = true;

        termios raw = orig;
        raw.c_lflag &= ~(static_cast<tcflag_t>(ICANON | ECHO | ISIG));
        raw.c_iflag &= ~(static_cast<tcflag_t>(ICRNL | IXON));
        raw.c_cc[VMIN]  = 0;
        raw.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &raw);

        savedStdinFlags_ = fcntl(STDIN_FILENO, F_GETFL, 0);
        fcntl(STDIN_FILENO, F_SETFL, savedStdinFlags_ | O_NONBLOCK);
    }

    // ----- 2. create renderer and attach to the terminal -----
    renderer_ = createRenderer(static_cast<uint32_t>(width_),
                               static_cast<uint32_t>(height_),
                               /*testing=*/false,
                               /*remote=*/false);
    if (!renderer_) {
        restoreStdin();
        std::fprintf(stderr, "OpenTuiView: createRenderer failed\n");
        return;
    }

    setUseThread(renderer_, false);
    setClearOnShutdown(renderer_, true);
    setupTerminal(renderer_, /*useAlternateScreen=*/true);
}

OpenTuiView::~OpenTuiView() {
    if (renderer_) {
        destroyRenderer(renderer_);
        renderer_ = nullptr;
    }
    restoreStdin();
}

void OpenTuiView::restoreStdin() {
    if (!stdinModified_) return;
    termios saved{};
    std::memcpy(&saved, savedTermios_, sizeof(saved));
    tcsetattr(STDIN_FILENO, TCSANOW, &saved);
    fcntl(STDIN_FILENO, F_SETFL, savedStdinFlags_);
    stdinModified_ = false;
}

// --------------------------------------------------------------------
// Main loop
// --------------------------------------------------------------------

const GameState& OpenTuiView::run(Engine& engine) {
    if (!renderer_) return engine.state();  // construction failed

    using clock = std::chrono::steady_clock;
    const auto targetFrame = std::chrono::milliseconds(16);
    auto previous = clock::now();

    while (!engine.state().gameOver) {
        const auto frameStart = clock::now();
        const float dt =
            std::chrono::duration<float>(frameStart - previous).count();
        previous = frameStart;

        pumpInput(engine);
        engine.applyInput(Action::None);  // release edge-trigger guards

        engine.update(dt);

        render(engine.state());

        const auto elapsed = clock::now() - frameStart;
        if (elapsed < targetFrame) {
            std::this_thread::sleep_for(targetFrame - elapsed);
        }
    }

    return engine.state();
}

void OpenTuiView::pumpInput(Engine& engine) {
    uint8_t buf[64];
    const ssize_t n = ::read(STDIN_FILENO, buf, sizeof(buf));
    if (n <= 0) return;

    size_t i = 0;
    while (i < static_cast<size_t>(n)) {
        // Try CSI arrow first
        Action a = Action::None;
        const size_t consumed = parseCsi(buf + i, static_cast<size_t>(n) - i, a);
        if (consumed > 0) {
            if (a != Action::None) engine.applyInput(a);
            i += consumed;
            continue;
        }

        // Lone ESC (no following [): drop it (could also map to Quit; we
        // already have 'q' for that).
        if (buf[i] == 0x1b) { ++i; continue; }

        const Action ascii = translateAscii(buf[i]);
        if (ascii != Action::None) engine.applyInput(ascii);
        ++i;
    }
}

// --------------------------------------------------------------------
// Rendering
// --------------------------------------------------------------------

void OpenTuiView::render(const GameState& s) {
    OpenTuiBuffer* buf = getNextBuffer(renderer_);
    if (!buf) return;

    bufferClear(buf, kBlack.data());

    // ---- Outer chrome ----
    drawBox(buf, 0, 0, kScreenWidth, kScreenHeight,
            kBorderColor, kBlack, "TETRIS Command Line Edition");

    drawText(buf, 2, kScreenHeight - 3,
             "<- v -> to move, z to rotate, p to pause,", kGray);
    drawText(buf, 2, kScreenHeight - 2,
             "space to use special, q to quit.", kGray);

    // ---- Field ----
    //
    // We draw each non-empty cell as a single character. The encoding is
    // the same as the original game:
    //   0      -> empty (space)
    //   1..7   -> 'A'..'G' (locked tetrominoes)
    //   8      -> '=' (line flashing for clear animation)
    //   9      -> '#' (border)
    static const char kGlyphs[] = " ABCDEFG=#";

    for (int x = 0; x < s.field.width(); ++x) {
        for (int y = 0; y < s.field.height(); ++y) {
            const int i = s.field.at(x, y);
            const char glyph = kGlyphs[i];
            const bool colored = (i > 0 && i < 8);
            const Color& fg = colored ? kBlack : kGray;
            const Color& bg = colored ? kWhite : kBlack;
            const char str[2] = {glyph, '\0'};
            drawText(buf, kFieldX + x, kFieldY + y, str, fg, &bg);
        }
    }

    // ---- Active piece (hidden during line-flash) ----
    if (s.lineFlashRemaining <= 0.0f) {
        const Color& fg = kBlack;
        const Color& bg = kWhite;
        for (int px = 0; px < 4; ++px) {
            for (int py = 0; py < 4; ++py) {
                if (kTetrominoes[s.currentPiece]
                                [Rotate(px, py, s.rotation)] == 'X') {
                    const char str[2] = {
                        static_cast<char>('A' + s.currentPiece), '\0'};
                    drawText(buf,
                             kFieldX + s.posX + px,
                             kFieldY + s.posY + py,
                             str, fg, &bg);
                }
            }
        }
    }

    // ---- Score panel ----
    drawBox(buf, kScoreX, kScoreY, kScoreW, kScoreH,
            kBorderColor, kBlack, "Score");
    {
        char tmp[16];
        const int len = std::snprintf(tmp, sizeof(tmp), "%u",
                                      static_cast<unsigned>(s.score));
        // Right-aligned inside the box
        const int innerRight = kScoreX + kScoreW - 2;  // last col inside border
        drawText(buf, innerRight - len + 1, kScoreY + 1, tmp, kWhite);
    }

    // ---- Next piece preview ----
    drawBox(buf, kNextX, kNextY, kNextW, kNextH,
            kBorderColor, kBlack, "Next");
    for (int px = 0; px < 4; ++px) {
        for (int py = 0; py < 4; ++py) {
            if (kTetrominoes[s.nextPiece][Rotate(px, py, 0)] == 'X') {
                const char str[2] = {
                    static_cast<char>('A' + s.nextPiece), '\0'};
                drawText(buf,
                         kNextX + 2 + px,
                         kNextY + 1 + py,
                         str, kBlack, &kWhite);
            }
        }
    }

    // ---- Special panel ----
    drawBox(buf, kSpecialX, kSpecialY, kSpecialW, kSpecialH,
            kBorderColor, kBlack, "Special");
    for (uint8_t i = 0; i < s.special; ++i) {
        // Right-to-left layout, same as the original: positions 6, 4, 2
        drawText(buf, kSpecialX + 6 - 2 * i, kSpecialY + 1, "*", kYellow);
    }

    // ---- Pause overlay ----
    if (s.paused) {
        drawText(buf, kFieldX + 1, kScreenHeight / 2,
                 " PAUSED!! ", kYellow, &kBlue);
    }

    ::render(renderer_, /*force=*/false);
}

}  // namespace tetris::ui
