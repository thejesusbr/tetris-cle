/* opentui_c.h
 * ----------------------------------------------------------------------------
 * Minimal C ABI declarations for the subset of anomalyco/opentui we use.
 *
 * The OpenTUI native core is written in Zig (`packages/core/src/zig/lib.zig`)
 * and exposes a C-compatible interface via `export fn` declarations. There is
 * no canonical .h file shipped with the library, so this header is hand
 * written from the Zig source. Keep the two in sync: when you bump the
 * submodule, scan `lib.zig` for signature changes.
 *
 * Conventions:
 *   - Colors are passed as pointers to 4 contiguous u16 values: [R, G, B, A].
 *     OpenTUI uses 16-bit per channel internally; for our purposes anything
 *     above 255 just scales linearly. The view layer wraps this into a
 *     friendlier `Color` struct.
 *   - Text is passed as (ptr, length); it is *not* required to be NUL
 *     terminated.
 *   - All renderer/buffer handles are opaque pointers.
 */

#ifndef TETRIS_OPENTUI_C_H
#define TETRIS_OPENTUI_C_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
   /* In C++ `bool` is a real keyword. */
#else
#  include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque handles. The Zig types behind these are
 * `renderer.CliRenderer` and `buffer.OptimizedBuffer`. */
typedef struct OpenTuiRenderer OpenTuiRenderer;
typedef struct OpenTuiBuffer   OpenTuiBuffer;

/* ------------------------------------------------------------------ */
/* Renderer lifecycle                                                  */
/* ------------------------------------------------------------------ */

/* Creates a renderer sized for the current terminal. `testing` and `remote`
 * should both be false for normal interactive use. */
OpenTuiRenderer* createRenderer(uint32_t width,
                                uint32_t height,
                                bool testing,
                                bool remote);

void destroyRenderer(OpenTuiRenderer* renderer);

/* Takes ownership of the terminal: switches to the alternate screen,
 * queries capabilities and prepares the output stream for buffered
 * rendering. Must be called once before the first render(). The matching
 * teardown is handled by destroyRenderer. */
void setupTerminal(OpenTuiRenderer* renderer, bool useAlternateScreen);

/* OpenTUI can drive its render pump on a background thread. We keep it
 * single-threaded by passing false; the main loop calls `render()`
 * explicitly each frame. */
void setUseThread(OpenTuiRenderer* renderer, bool useThread);

/* When true, the renderer clears the surface as part of its shutdown
 * sequence. Useful with non-alternate-screen rendering; harmless with
 * alt-screen. */
void setClearOnShutdown(OpenTuiRenderer* renderer, bool clear);

/* Wipes the terminal back to its original state. Call before exit so
 * the user gets their shell prompt back. */
void clearTerminal(OpenTuiRenderer* renderer);

/* Returns the buffer to draw into for the next frame. The pointer is
 * valid until the next call to `render()`. */
OpenTuiBuffer* getNextBuffer(OpenTuiRenderer* renderer);

/* Presents the buffer prepared via getNextBuffer. Pass force=true to
 * disable diff optimization (useful right after a resize). */
void render(OpenTuiRenderer* renderer, bool force);

/* ------------------------------------------------------------------ */
/* Buffer drawing primitives                                           */
/* ------------------------------------------------------------------ */

uint32_t getBufferWidth(OpenTuiBuffer* buffer);
uint32_t getBufferHeight(OpenTuiBuffer* buffer);

/* Fills the entire buffer with `bg`. `bg` is a pointer to 4 u16s. */
void bufferClear(OpenTuiBuffer* buffer, const uint16_t* bg);

/* Draws `textLen` bytes of UTF-8 text starting at (x, y). `bg` may be
 * NULL to keep the existing background. `attributes` is a bitmask of
 * style bits (bold, dim, italic, etc.); pass 0 for plain text. */
void bufferDrawText(OpenTuiBuffer* buffer,
                    const uint8_t* text,
                    size_t          textLen,
                    uint32_t        x,
                    uint32_t        y,
                    const uint16_t* fg,
                    const uint16_t* bg,
                    uint32_t        attributes);

/* Sets a single cell. `ch` is a Unicode codepoint (not UTF-8). */
void bufferSetCell(OpenTuiBuffer* buffer,
                   uint32_t        x,
                   uint32_t        y,
                   uint32_t        ch,
                   const uint16_t* fg,
                   const uint16_t* bg,
                   uint32_t        attributes);

/* Paints a solid rectangle of background color. */
void bufferFillRect(OpenTuiBuffer* buffer,
                    uint32_t        x,
                    uint32_t        y,
                    uint32_t        width,
                    uint32_t        height,
                    const uint16_t* bg);

/* Draws a box with the given border. `borderChars` is an array of 8
 * Unicode codepoints in this order: TL, TR, BL, BR, H, V, T-junctions...
 * For our needs we pass the standard light-line set.
 *
 * `packedOptions` bit layout (from lib.zig):
 *   bit 0  : draw left   border
 *   bit 1  : draw bottom border
 *   bit 2  : draw right  border
 *   bit 3  : draw top    border
 *   bit 4  : fill interior with background
 *   bits 5-6: title alignment
 *   bits 7-8: bottom title alignment
 */
void bufferDrawBox(OpenTuiBuffer*  buffer,
                   int32_t          x,
                   int32_t          y,
                   uint32_t         width,
                   uint32_t         height,
                   const uint32_t*  borderChars,
                   uint32_t         packedOptions,
                   const uint16_t*  borderColor,
                   const uint16_t*  backgroundColor,
                   const uint8_t*   title,         /* may be NULL */
                   uint32_t         titleLen,
                   const uint8_t*   bottomTitle,   /* may be NULL */
                   uint32_t         bottomTitleLen);

/* ------------------------------------------------------------------ */
/* Input: global event callback                                        */
/* ------------------------------------------------------------------ */

/* Signature for the event callback. Both `name` and `data` are arrays of
 * bytes whose length is given separately (no NUL terminator). The view
 * is responsible for parsing the (name, data) pair into a high-level
 * action. Pass NULL to unregister. */
typedef void (*OpenTuiEventCallback)(const uint8_t* namePtr,
                                     size_t          nameLen,
                                     const uint8_t* dataPtr,
                                     size_t          dataLen);

void setEventCallback(OpenTuiEventCallback callback);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#endif  /* TETRIS_OPENTUI_C_H */
