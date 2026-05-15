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

    bool run(Engine& engine) override;

private:
    void render(const GameState& s);

    // Reads whatever bytes stdin has waiting (raw mode, non-blocking),
    // parses them into Actions and dispatches each one to the engine.
    // Returns false if the player hit 'quit', true otherwise.
    bool pumpInput(Engine& engine);

    // Restores stdin to its original termios state. Idempotent.
    void restoreStdin();

    OpenTuiRenderer* renderer_ = nullptr;

    // Tracks whether render() has been called yet. The first call uses
    // force=true so the diff doesn't skip cells that happen to look
    // unchanged compared to the renderer's post-init baseline buffer.
    bool firstRender_ = true;

    // Renderer surface size (matches the terminal's columns x rows so we
    // can paint a black background everywhere and only place the actual
    // game panel where there's room for it).
    int termCols_ = 0;
    int termRows_ = 0;

    // Top-left corner of the centered game panel inside the renderer
    // surface. The panel itself is kPanelWidth x kPanelHeight (constants
    // defined in the .cpp file).
    int panelX_ = 0;
    int panelY_ = 0;

    // If the terminal is too small the view enters a "too-small" fallback
    // state: it doesn't try to lay out the panel, just shows a message.
    bool terminalTooSmall_ = false;

    // Original termios saved so we can restore the terminal on exit.
    // Stored as raw bytes to avoid leaking <termios.h> into this header.
    bool       stdinModified_ = false;
    alignas(8) unsigned char savedTermios_[64] = {0};
    int        savedStdinFlags_ = 0;
};

}  // namespace tetris::ui

#endif  // TETRIS_UI_OPENTUI_VIEW_HPP
