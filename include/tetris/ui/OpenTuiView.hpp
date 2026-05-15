#ifndef TETRIS_UI_OPENTUI_VIEW_HPP
#define TETRIS_UI_OPENTUI_VIEW_HPP

#include <atomic>
#include <queue>

#include "tetris/ui/IView.hpp"

// Forward declarations for the C ABI handles so this header doesn't
// pull opentui_c.h into every translation unit.
struct OpenTuiRenderer;
struct OpenTuiBuffer;

namespace tetris::ui {

// OpenTUI-backed view. Uses the native Zig renderer for drawing and a
// raw-mode stdin reader for input (OpenTUI's C ABI does not surface
// keyboard events itself -- that part is implemented in TypeScript in
// the upstream project).
class OpenTuiView : public IView {
public:
    OpenTuiView();
    ~OpenTuiView() override;

    OpenTuiView(const OpenTuiView&) = delete;
    OpenTuiView& operator=(const OpenTuiView&) = delete;

    const GameState& run(Engine& engine) override;

private:
    void render(const GameState& s);

    // Reads whatever bytes stdin has waiting (raw mode, non-blocking),
    // parses them into Actions and dispatches each one to the engine.
    void pumpInput(Engine& engine);

    // Restores stdin to its original termios state. Idempotent.
    void restoreStdin();

    OpenTuiRenderer* renderer_ = nullptr;

    // Cached layout. Width/height of the renderer surface.
    int width_  = 42;
    int height_ = 23;

    // Original termios saved so we can restore the terminal on exit.
    // Stored as raw bytes to avoid leaking <termios.h> into this header.
    bool       stdinModified_ = false;
    alignas(8) unsigned char savedTermios_[64] = {0};
    int        savedStdinFlags_ = 0;
};

}  // namespace tetris::ui

#endif  // TETRIS_UI_OPENTUI_VIEW_HPP
