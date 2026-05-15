#ifndef TETRIS_ENGINE_HPP
#define TETRIS_ENGINE_HPP

#include <cstdint>
#include <random>

#include "tetris/GameState.hpp"
#include "tetris/Input.hpp"
#include "tetris/Tetromino.hpp"

namespace tetris {

// Pure (no I/O) Tetris engine. The view drives it by:
//   1. calling applyInput() for each player action received
//   2. calling update(dtSeconds) once per frame
//   3. reading state() for rendering
//
// All timing is expressed in seconds. The engine has no notion of frame
// rate or wall-clock; it advances by the delta-time it is given.
class Engine {
public:
    // Animation duration for full-line flashing, in seconds. Replaces the
    // original blocking 400 ms sleep.
    static constexpr float kLineFlashSeconds = 0.4f;

    // Initial drop interval (seconds between automatic 1-cell drops) and
    // the floor we never go below. Picked to match the original feel
    // (60 ticks * 16 ms = 960 ms initially; 10 ticks * 16 ms = 160 ms at
    // top speed).
    static constexpr float kInitialDropInterval = 0.96f;
    static constexpr float kMinDropInterval     = 0.16f;
    static constexpr float kSpeedupStep         = 0.0133f;  // ~16 ms

    explicit Engine(uint64_t seed);

    // Records a player intent. Multiple actions per frame are supported.
    // Movement actions are evaluated immediately against the current
    // state; pause and quit toggle their respective flags.
    void applyInput(Action action);

    // Advances the simulation by `dtSeconds`. Handles automatic drop,
    // line-flash animation, line clearing, special counter and game-over
    // detection. Safe to call with dt == 0.
    void update(float dtSeconds);

    const GameState& state() const { return state_; }

private:
    // Internal helpers
    void spawnNewPiece();
    void lockAndAdvance();           // lock current piece, mark lines, pick next
    void awardSpecialIfNeeded();     // grant special charges based on score

    GameState state_;

    // Drop timing (seconds)
    float dropInterval_   = kInitialDropInterval;
    float dropAccumulator_ = 0.0f;

    // Edge-trigger guards (so a key held down doesn't repeat every frame)
    bool rotatePending_ = false;
    bool pausePending_  = false;

    // Score milestones used to award specials (1 special per 1000 points,
    // capped to 3 charges, same rule as the original code).
    uint32_t scoreMilestoneCounter_ = 0;

    // Number of pieces locked into the field; used to ramp speed up.
    uint32_t pieceCount_ = 0;

    // RNG
    std::mt19937_64 rng_;
    std::uniform_int_distribution<int> pieceDist_{0, kTetrominoCount - 1};
};

}  // namespace tetris

#endif  // TETRIS_ENGINE_HPP
