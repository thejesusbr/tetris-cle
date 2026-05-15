#include "tetris/ui/OpenTuiView.hpp"

#include <fcntl.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>

#include "opentui_c.h"
#include "tetris/Tetromino.hpp"

namespace tetris::ui {

namespace {

// ====================================================================
// Color palette
// ====================================================================
//
// OpenTUI represents colors as 4 contiguous u16 channels: R, G, B, A.
// Truecolor terminals get the values verbatim; 256-color terminals
// snap to the nearest palette entry. We use the Tetris Guideline 2002
// palette for the seven tetrominoes so the game looks recognizable to
// anyone familiar with modern Tetris releases.

using Color = std::array<uint16_t, 4>;

// Helper to create RGBA colors matching OpenTui's internal [4]u16 layout
// where the low byte is the channel and the high byte is metadata.
// Passing 255 for alpha with 0 for metadata sets Intent=RGB.
inline constexpr Color rgb(int r, int g, int b) {
    return {static_cast<uint16_t>(r),
            static_cast<uint16_t>(g),
            static_cast<uint16_t>(b),
            255};  // alpha = 255, metadata = 0
}

constexpr Color kBlack       = rgb(  0,   0,   0);
constexpr Color kWhite       = rgb(255, 255, 255);
constexpr Color kGray        = rgb(180, 180, 180);
constexpr Color kDimGray     = rgb( 90,  90,  90);
constexpr Color kBorderColor = rgb(160, 160, 160);
constexpr Color kPauseFg     = rgb(255, 215,  64);   // amber-ish yellow
constexpr Color kPauseBg     = rgb( 20,  40, 110);   // deep blue
constexpr Color kFieldBg     = rgb( 10,  10,  20);   // very dark blueish

// Tetris Guideline 2002 colors, indexed by tetromino id 0..6 which
// matches the order in tetris::kTetrominoes:
//   0 -> I (vertical bar)  -> cyan
//   1 -> L                  -> orange  (this codebase swaps L/J vs guideline,
//   2 -> J                  -> blue     but we keep the visual identity)
//   3 -> S                  -> green
//   4 -> Z                  -> red
//   5 -> T                  -> purple
//   6 -> O (square)         -> yellow
constexpr std::array<Color, 7> kPieceColors = {{
    rgb(  0, 200, 220),  // I  cyan
    rgb(230, 130,  30),  // L  orange
    rgb( 40,  90, 220),  // J  blue
    rgb( 60, 200,  80),  // S  green
    rgb(220,  60,  60),  // Z  red
    rgb(170,  80, 220),  // T  purple
    rgb(230, 210,  60),  // O  yellow
}};

// ====================================================================
// Layout (cell-doubling)
// ====================================================================
//
// Terminal cells are roughly 2x as tall as they are wide (font-dependent
// but ~2:1 is the rule of thumb). To make the tetrominoes look square
// we draw every logical playfield cell as TWO horizontal terminal
// cells. The same doubling is applied to the next-piece preview.
//
// Doubled layout (each digit in the diagram is one terminal column):
//
//     0         1         2         3         4         5         6
//     0123456789012345678901234567890123456789012345678901234567890123
//   0 +----------------------- TETRIS CLE ---------------------------+
//   1 |                                                              |
//   2 | +========================+   +-- Score ----+                 |
//   3 | |##                    ##|   |             |                 |
//   4 | |##                    ##|   +-------------+                 |
//   5 | |##                    ##|   +-- Next --+ +-- Special --+    |
//   6 | |##                    ##|   |          | |             |    |
//   7 | |##                    ##|   |          | +-------------+    |
//   8 | |##                    ##|   |          |                    |
//   9 | |##                    ##|   |          |                    |
//  10 | |##                    ##|   +----------+                    |
//  11 | |##                    ##|                                   |
//  12 | |##                    ##|                                   |
//  13 | |##                    ##|                                   |
//  14 | |##                    ##|                                   |
//  15 | |##                    ##|                                   |
//  16 | |##                    ##|                                   |
//  17 | |##                    ##|                                   |
//  18 | |##                    ##|                                   |
//  19 | |##                    ##|                                   |
//  20 | |########################|                                   |
//  21 | |                                                            |
//  22 | |  <- v -> move    z rotate    space special                 |
//  23 | |  p pause         q quit                                    |
//  24 +--------------------------------------------------------------+
//
// kFieldCols = kFieldWidth * 2     (= 24 columns inside the playfield box)
// kFieldRows = kFieldHeight        (= 18 rows)
// kPanelWidth/Height: the full panel above.

constexpr int kCellW = 2;                    // terminal cells per playfield col
constexpr int kCellH = 1;                    // terminal cells per playfield row

constexpr int kPanelWidth  = 64;
constexpr int kPanelHeight = 25;

// Position of the playfield (inside the panel; panel-relative).
constexpr int kFieldX = 2;
constexpr int kFieldY = 2;

// Side panels (panel-relative, doubled-pixel coordinates).
constexpr int kScoreX = 32, kScoreY = 2, kScoreW = 14, kScoreH = 3;
constexpr int kNextX  = 32, kNextY  = 5, kNextW  = 12, kNextH  = 6;
constexpr int kSpecialX = 46, kSpecialY = 5, kSpecialW = 15, kSpecialH = 3;

// Help text rows (panel-relative).
constexpr int kHelpRowA = kPanelHeight - 3;
constexpr int kHelpRowB = kPanelHeight - 2;

// Minimum terminal size required to fit the panel + a 1-cell margin.
constexpr int kMinCols = kPanelWidth + 2;
constexpr int kMinRows = kPanelHeight + 1;

// ====================================================================
// Box drawing characters
// ====================================================================

constexpr std::array<uint32_t, 8> kLightBox = {
    U'\u250C', U'\u2510', U'\u2514', U'\u2518',  // corners ┌ ┐ └ ┘
    U'\u2500', U'\u2502',                        // horizontal ─, vertical │
    U'\u251C', U'\u2524',                        // t-junctions ├ ┤
};

// bit-packed options for bufferDrawBox: all 4 sides + fill interior
constexpr uint32_t kAllSidesAndFill = 0b11111;

// Unicode "FULL BLOCK". One character per terminal cell; with cell
// doubling, a logical piece cell is rendered as two adjacent full
// blocks of the same color, giving an almost-square look.
constexpr const char kFullBlock[]  = "\xE2\x96\x88";    // U+2588 █
// A slightly dimmer block, used for the flashing line-clear animation.
constexpr const char kMediumShade[] = "\xE2\x96\x92";   // U+2592 ▒
// Wall character: a light vertical bar repeated. Looks like a thin
// frame and reads nicely as "this is the cage", not as content.
constexpr const char kWallBlock[]  = "\xE2\x96\x88";    // also U+2588, but in dim gray

// ====================================================================
// Helpers
// ====================================================================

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

// Paints a doubled "logical cell" at (logicalX, logicalY) inside the
// playfield with the given color. Effectively draws two adjacent full
// blocks at panel-relative coordinates.
inline void drawPieceCell(OpenTuiBuffer* buf, int panelX, int panelY,
                          int logicalX, int logicalY,
                          const Color& color, const Color& bg,
                          const char* glyph = kFullBlock) {
    const int sx = panelX + kFieldX + logicalX * kCellW;
    const int sy = panelY + kFieldY + logicalY * kCellH;
    drawText(buf, sx,     sy, glyph, color, &bg);
    drawText(buf, sx + 1, sy, glyph, color, &bg);
}

// ====================================================================
// Input parsing (unchanged)
// ====================================================================

Action translateAscii(uint8_t c) {
    switch (c) {
        case 'p': case 'P': return Action::Pause;
        case 'q': case 'Q': return Action::Quit;
        case 'z': case 'Z': return Action::Rotate;
        case ' ':           return Action::Special;
        default:            return Action::None;
    }
}

size_t parseCsi(const uint8_t* buf, size_t len, Action& out) {
    if (len < 3 || buf[0] != 0x1b || buf[1] != '[') return 0;
    switch (buf[2]) {
        case 'A': out = Action::None;  return 3;
        case 'B': out = Action::Down;  return 3;
        case 'C': out = Action::Right; return 3;
        case 'D': out = Action::Left;  return 3;
        default:  return 0;
    }
}

// ====================================================================
// Terminal size detection
// ====================================================================

struct TermSize { int cols; int rows; };

TermSize queryTerminalSize() {
    winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        return {static_cast<int>(ws.ws_col), static_cast<int>(ws.ws_row)};
    }
    // Reasonable default if the ioctl fails (e.g. running inside a pty
    // that hasn't reported a size yet).
    return {80, 24};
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

        // We DO NOT set O_NONBLOCK here because stdin and stdout often share
        // the same file description. Setting O_NONBLOCK on stdin would make
        // stdout non-blocking too, causing large ANSI bursts (like the first
        // frame's full-screen clear/draw) to be truncated with EAGAIN, leading
        // to half-rendered screens. termios VMIN=0/VTIME=0 is sufficient for
        // non-blocking TTY reads.
    }

    // ----- 2. measure the terminal & compute centering -----
    const TermSize sz = queryTerminalSize();
    termCols_ = sz.cols;
    termRows_ = sz.rows;
    terminalTooSmall_ = (termCols_ < kMinCols) || (termRows_ < kMinRows);

    if (terminalTooSmall_) {
        // Center an error label on whatever space we have.
        panelX_ = 0;
        panelY_ = 0;
    } else {
        panelX_ = (termCols_ - kPanelWidth)  / 2;
        panelY_ = (termRows_ - kPanelHeight) / 2;
    }

    // ----- 3. create renderer at the full terminal size -----
    renderer_ = createRenderer(static_cast<uint32_t>(termCols_),
                               static_cast<uint32_t>(termRows_),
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

    // After taking over the terminal, blank it once. Two reasons:
    //
    // 1. Entering the alt-screen does not guarantee a clean surface --
    //    some terminals keep whatever was in the alt-buffer from the
    //    previous program.
    // 2. The renderer's first diff pass compares the (still empty)
    //    nextRenderBuffer against the post-init currentRenderBuffer,
    //    and only emits cells where the two differ. If we don't force
    //    a known-blank physical surface, untouched areas of the buffer
    //    leave whatever the terminal showed before us visible.
    //
    // The first render() call below uses force=true for the same
    // reason: it guarantees every cell of our first frame reaches the
    // terminal, regardless of what the diff thinks.
    clearTerminal(renderer_);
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
    stdinModified_ = false;
}

// --------------------------------------------------------------------
// Main loop
// --------------------------------------------------------------------

bool OpenTuiView::run(Engine& engine) {
    if (!renderer_) return false;

    // If the terminal is too small we show a static message and wait
    // for the player to press q. The game does not progress.
    if (terminalTooSmall_) {
        OpenTuiBuffer* buf = getNextBuffer(renderer_);
        if (buf) {
            bufferClear(buf, kBlack.data());
            char line1[96];
            std::snprintf(line1, sizeof(line1),
                          "Terminal too small: %dx%d. Need at least %dx%d.",
                          termCols_, termRows_, kMinCols, kMinRows);
            const int y = termRows_ / 2;
            drawText(buf, 1, y,     line1, kWhite);
            drawText(buf, 1, y + 1, "Resize the window and restart. Press q to quit.",
                     kGray);
            ::render(renderer_, /*force=*/true);
        }

        // Wait for q.
        while (!engine.state().gameOver) {
            uint8_t b[8];
            const ssize_t n = ::read(STDIN_FILENO, b, sizeof(b));
            for (ssize_t i = 0; i < n; ++i) {
                if (b[i] == 'q' || b[i] == 'Q') {
                    return false;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        return false;
    }

    using clock = std::chrono::steady_clock;
    const auto targetFrame = std::chrono::milliseconds(16);
    auto previous = clock::now();

    while (!engine.state().gameOver) {
        const auto frameStart = clock::now();
        const float dt =
            std::chrono::duration<float>(frameStart - previous).count();
        previous = frameStart;

        if (!pumpInput(engine)) {
            return false;
        }
        engine.applyInput(Action::None);

        engine.update(dt);

        render(engine.state());

        const auto elapsed = clock::now() - frameStart;
        if (elapsed < targetFrame) {
            std::this_thread::sleep_for(targetFrame - elapsed);
        }
    }

    // Game Over screen loop
    render(engine.state());

    while (true) {
        uint8_t b[8];
        const ssize_t n = ::read(STDIN_FILENO, b, sizeof(b));
        for (ssize_t i = 0; i < n; ++i) {
            if (b[i] == 'q' || b[i] == 'Q') return false;
            if (b[i] == ' ') return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

bool OpenTuiView::pumpInput(Engine& engine) {
    uint8_t buf[64];
    const ssize_t n = ::read(STDIN_FILENO, buf, sizeof(buf));
    if (n <= 0) return true;

    size_t i = 0;
    while (i < static_cast<size_t>(n)) {
        Action a = Action::None;
        const size_t consumed = parseCsi(buf + i, static_cast<size_t>(n) - i, a);
        if (consumed > 0) {
            if (a != Action::None) engine.applyInput(a);
            i += consumed;
            continue;
        }
        if (buf[i] == 0x1b) { ++i; continue; }
        const Action ascii = translateAscii(buf[i]);
        if (ascii == Action::Quit) return false;
        if (ascii != Action::None) engine.applyInput(ascii);
        ++i;
    }
    return true;
}

// --------------------------------------------------------------------
// Rendering
// --------------------------------------------------------------------

void OpenTuiView::render(const GameState& s) {
    OpenTuiBuffer* buf = getNextBuffer(renderer_);
    if (!buf) return;

    // 1. Wipe entire surface to black so we don't see stale content if
    //    the terminal was resized between frames.
    bufferClear(buf, kBlack.data());

    const int px = panelX_;
    const int py = panelY_;

    // 2. Outer panel chrome with title.
    drawBox(buf, px, py, kPanelWidth, kPanelHeight,
            kBorderColor, kBlack, "TETRIS Command Line Edition");

    // Help lines.
    drawText(buf, px + 2, py + kHelpRowA,
             "\xE2\x86\x90 \xE2\x86\x93 \xE2\x86\x92 move    z rotate    "
             "space special",
             kGray);
    drawText(buf, px + 2, py + kHelpRowB,
             "p pause         q quit", kGray);

    // 3. Playfield frame. Inside it the cells are kFieldWidth * kCellW
    //    columns wide (24) and kFieldHeight rows tall (18). We draw the
    //    bounding box one cell larger on each side.
    const int fieldBoxW = kFieldWidth  * kCellW + 2;
    const int fieldBoxH = kFieldHeight + 2;
    drawBox(buf,
            px + kFieldX - 1, py + kFieldY - 1,
            fieldBoxW, fieldBoxH,
            kBorderColor, kFieldBg);

    // 4. Field cells.
    for (int x = 0; x < kFieldWidth; ++x) {
        for (int y = 0; y < kFieldHeight; ++y) {
            const uint8_t c = s.field.at(x, y);
            if (c == kCellEmpty) continue;

            if (c >= 1 && c <= 7) {
                const Color& col = kPieceColors[c - 1];
                drawPieceCell(buf, px, py, x, y, col, kFieldBg);
            } else if (c == kCellFlash) {
                drawPieceCell(buf, px, py, x, y, kWhite, kFieldBg,
                              kMediumShade);
            } else if (c == kCellBorder) {
                // The bottom row's border cells are part of the field
                // proper; we render them in dim gray so they read as
                // "floor", not as a piece.
                drawPieceCell(buf, px, py, x, y, kDimGray, kFieldBg);
            }
        }
    }

    // 5. Active piece (hidden while the line-flash animation runs).
    if (s.lineFlashRemaining <= 0.0f) {
        const Color& col = kPieceColors[s.currentPiece];
        for (int qx = 0; qx < 4; ++qx) {
            for (int qy = 0; qy < 4; ++qy) {
                if (kTetrominoes[s.currentPiece]
                                [Rotate(qx, qy, s.rotation)] == 'X') {
                    drawPieceCell(buf, px, py,
                                  s.posX + qx, s.posY + qy,
                                  col, kFieldBg);
                }
            }
        }
    }

    // 6. Score panel.
    drawBox(buf, px + kScoreX, py + kScoreY, kScoreW, kScoreH,
            kBorderColor, kBlack, "Score");
    {
        char tmp[16];
        const int len = std::snprintf(tmp, sizeof(tmp), "%u",
                                      static_cast<unsigned>(s.score));
        const int innerRight = px + kScoreX + kScoreW - 2;
        drawText(buf, innerRight - len + 1, py + kScoreY + 1, tmp, kWhite);
    }

    // 7. Next piece preview. We render the upcoming piece using cell
    //    doubling too, so it has the same look as on the field.
    drawBox(buf, px + kNextX, py + kNextY, kNextW, kNextH,
            kBorderColor, kFieldBg, "Next");
    {
        // 4x4 preview, doubled => 8 columns wide x 4 rows tall.
        const int previewX = px + kNextX + 2;
        const int previewY = py + kNextY + 1;
        const Color& col = kPieceColors[s.nextPiece];
        for (int qx = 0; qx < 4; ++qx) {
            for (int qy = 0; qy < 4; ++qy) {
                if (kTetrominoes[s.nextPiece]
                                [Rotate(qx, qy, 0)] == 'X') {
                    drawText(buf, previewX + qx * kCellW,     previewY + qy,
                             kFullBlock, col, &kFieldBg);
                    drawText(buf, previewX + qx * kCellW + 1, previewY + qy,
                             kFullBlock, col, &kFieldBg);
                }
            }
        }
    }

    // 8. Special panel: up to 3 yellow stars, right-to-left.
    drawBox(buf, px + kSpecialX, py + kSpecialY,
            kSpecialW, kSpecialH,
            kBorderColor, kBlack, "Special");
    for (uint8_t i = 0; i < s.special; ++i) {
        // Use a black star (U+2605 ★) which renders solidly on most fonts.
        const int cx = px + kSpecialX + kSpecialW - 3 - 2 * i;
        drawText(buf, cx, py + kSpecialY + 1, "\xE2\x98\x85",
                 kPauseFg);
    }

    // 9. Pause overlay -- a centered pill over the playfield.
    if (s.paused) {
        const char* msg = " PAUSED ";
        const int msgLen = static_cast<int>(std::strlen(msg));
        const int fieldCenterX = px + kFieldX + (kFieldWidth  * kCellW) / 2;
        const int fieldCenterY = py + kFieldY + kFieldHeight / 2;
        drawText(buf, fieldCenterX - msgLen / 2, fieldCenterY,
                 msg, kPauseFg, &kPauseBg);
    }

    if (s.gameOver) {
        const int boxW = 24;
        const int boxH = 6;
        const int boxX = px + kFieldX + (kFieldWidth * kCellW - boxW) / 2;
        const int boxY = py + kFieldY + kFieldHeight / 2 - 3;

        drawBox(buf, boxX, boxY, boxW, boxH, kBorderColor, kPauseBg, " GAME OVER ");

        char scoreStr[32];
        std::snprintf(scoreStr, sizeof(scoreStr), "Final Score: %u", static_cast<unsigned>(s.score));

        // Center the score and menu text
        const int innerWidth = boxW - 2;
        const int scoreLen = static_cast<int>(std::strlen(scoreStr));
        const int scoreX = boxX + 1 + (innerWidth - scoreLen) / 2;
        drawText(buf, scoreX, boxY + 2, scoreStr, kWhite, &kPauseBg);

        const char* playAgainMsg = "Space - Play Again";
        const int playAgainLen = static_cast<int>(std::strlen(playAgainMsg));
        const int playAgainX = boxX + 1 + (innerWidth - playAgainLen) / 2;
        drawText(buf, playAgainX, boxY + 4, playAgainMsg, kPauseFg, &kPauseBg);

        const char* quitMsg = "Q - Quit";
        const int quitLen = static_cast<int>(std::strlen(quitMsg));
        const int quitX = boxX + 1 + (innerWidth - quitLen) / 2;
        drawText(buf, quitX, boxY + 5, quitMsg, kGray, &kPauseBg);
    }

    const bool force = firstRender_;
    firstRender_ = false;
    ::render(renderer_, force);
}

}  // namespace tetris::ui
