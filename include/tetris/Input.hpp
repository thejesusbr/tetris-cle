#ifndef TETRIS_INPUT_HPP
#define TETRIS_INPUT_HPP

namespace tetris {

// High-level player intents. The View layer is responsible for translating
// raw key events (ncurses, OpenTUI, etc.) into these actions and feeding
// them to the engine.
enum class Action {
    None,
    Left,
    Right,
    Down,
    Rotate,
    Pause,
    Special,
    Quit,
};

}  // namespace tetris

#endif  // TETRIS_INPUT_HPP
