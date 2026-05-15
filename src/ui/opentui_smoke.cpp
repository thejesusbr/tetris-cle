// opentui_smoke.cpp
// ----------------------------------------------------------------------------
// Smallest possible program that proves the C++ side can link and call
// into the OpenTUI shared library. It performs no actual rendering, so
// it's safe to run in non-interactive environments (CI, scripts).
//
// What it does:
//   1. Registers a no-op event callback (validates `setEventCallback`).
//   2. Asks OpenTUI to create a renderer with `remote = true`. Remote
//      mode does not write to stdout, which makes the program safe to
//      execute on a pipe or in a non-TTY environment.
//   3. Verifies that `getNextBuffer` returns a non-null buffer and that
//      its reported dimensions match what we asked for.
//   4. Cleans up.
//
// On success it prints "opentui smoke ok\n" and exits 0. Any failure
// prints a message and exits 1.

#include <cstdio>
#include <cstdlib>

#include "opentui_c.h"

namespace {

void noopEventCallback(const uint8_t* /*namePtr*/, size_t /*nameLen*/,
                       const uint8_t* /*dataPtr*/, size_t /*dataLen*/) {
    // Intentionally empty.
}

}  // namespace

int main() {
    setEventCallback(noopEventCallback);

    constexpr uint32_t kWidth  = 40;
    constexpr uint32_t kHeight = 12;

    OpenTuiRenderer* renderer =
        createRenderer(kWidth, kHeight, /*testing=*/true, /*remote=*/true);
    if (!renderer) {
        std::fprintf(stderr, "createRenderer returned null\n");
        return 1;
    }

    setUseThread(renderer, false);

    OpenTuiBuffer* buf = getNextBuffer(renderer);
    if (!buf) {
        std::fprintf(stderr, "getNextBuffer returned null\n");
        destroyRenderer(renderer);
        return 1;
    }

    const uint32_t w = getBufferWidth(buf);
    const uint32_t h = getBufferHeight(buf);
    if (w != kWidth || h != kHeight) {
        std::fprintf(stderr,
                     "buffer size mismatch: got %ux%u, expected %ux%u\n",
                     w, h, kWidth, kHeight);
        destroyRenderer(renderer);
        return 1;
    }

    // Sanity: clear the buffer so any internal write paths are exercised.
    const uint16_t kBlack[4] = {0, 0, 0, 65535};
    bufferClear(buf, kBlack);

    // Unregister the callback to avoid any post-destroy invocation.
    setEventCallback(nullptr);

    destroyRenderer(renderer);

    std::printf("opentui smoke ok\n");
    return 0;
}
