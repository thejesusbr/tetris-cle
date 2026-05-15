#include "tetris/Engine.hpp"

#include <algorithm>

#include "tetris/Tetromino.hpp"

namespace tetris {

Engine::Engine(uint64_t seed) : rng_(seed) {
    state_.currentPiece = pieceDist_(rng_);
    state_.nextPiece    = pieceDist_(rng_);
    state_.rotation     = 0;
    state_.posX         = state_.field.width() / 2 - 2;
    state_.posY         = 0;
}

void Engine::applyInput(Action action) {
    // While the line-clear animation is running, ignore movement so the
    // player can clearly see what's being removed (matches the spirit of
    // the original blocking sleep). Pause/quit still work.
    const bool animating = state_.lineFlashRemaining > 0.0f;

    switch (action) {
        case Action::Pause:
            if (!pausePending_) {
                state_.paused = !state_.paused;
                pausePending_ = true;
            }
            break;

        case Action::Quit:
            state_.gameOver = true;
            break;

        case Action::Left:
            if (state_.paused || animating) break;
            if (state_.field.fits(state_.currentPiece, state_.rotation,
                                  state_.posX - 1, state_.posY)) {
                --state_.posX;
            }
            break;

        case Action::Right:
            if (state_.paused || animating) break;
            if (state_.field.fits(state_.currentPiece, state_.rotation,
                                  state_.posX + 1, state_.posY)) {
                ++state_.posX;
            }
            break;

        case Action::Down:
            if (state_.paused || animating) break;
            if (state_.field.fits(state_.currentPiece, state_.rotation,
                                  state_.posX, state_.posY + 1)) {
                ++state_.posY;
            }
            break;

        case Action::Rotate:
            if (state_.paused || animating) break;
            if (!rotatePending_ &&
                state_.field.fits(state_.currentPiece, state_.rotation + 1,
                                  state_.posX, state_.posY)) {
                ++state_.rotation;
            }
            rotatePending_ = true;
            break;

        case Action::Special:
            if (state_.paused || animating) break;
            if (state_.special > 0) {
                --state_.special;
                std::swap(state_.currentPiece, state_.nextPiece);
            }
            break;

        case Action::None:
            // The view should send a `None` once per frame *after* draining
            // its queue so the engine can release the edge-trigger guards.
            rotatePending_ = false;
            pausePending_  = false;
            break;
    }
}

void Engine::update(float dtSeconds) {
    if (state_.gameOver) return;
    if (state_.paused)   return;

    // 1. Resolve line-clear animation first. While the timer is running we
    //    don't drop the next piece (the player must see the flashing rows).
    if (state_.lineFlashRemaining > 0.0f) {
        state_.lineFlashRemaining -= dtSeconds;
        if (state_.lineFlashRemaining <= 0.0f) {
            state_.field.clearLines(state_.flashingLines);
            state_.flashingLines.clear();
            state_.lineFlashRemaining = 0.0f;
        }
        return;
    }

    // 2. Gravity tick
    dropAccumulator_ += dtSeconds;
    while (dropAccumulator_ >= dropInterval_) {
        dropAccumulator_ -= dropInterval_;

        if (state_.field.fits(state_.currentPiece, state_.rotation,
                              state_.posX, state_.posY + 1)) {
            ++state_.posY;
        } else {
            lockAndAdvance();
            // If the animation kicked in or game ended, stop here.
            if (state_.lineFlashRemaining > 0.0f || state_.gameOver) return;
        }
    }
}

void Engine::lockAndAdvance() {
    state_.field.lockPiece(state_.currentPiece, state_.rotation,
                           state_.posX, state_.posY);

    ++pieceCount_;

    // Ramp speed up every 10 pieces, mirroring the original behavior but
    // in seconds. We subtract one "tick" worth of interval (~16 ms).
    if (pieceCount_ % 10 == 0 && dropInterval_ > kMinDropInterval) {
        dropInterval_ = std::max(kMinDropInterval, dropInterval_ - kSpeedupStep);
    }

    // Flag full lines for the animation.
    state_.flashingLines = state_.field.markFullLines(state_.posY);

    // Scoring: 25 per locked piece + 2^n * 100 for cleared lines.
    state_.score += 25;
    if (!state_.flashingLines.empty()) {
        state_.score += (1u << state_.flashingLines.size()) * 100u;
    }

    awardSpecialIfNeeded();

    // Trigger animation if any line is flashing; otherwise spawn next piece
    // immediately.
    if (!state_.flashingLines.empty()) {
        state_.lineFlashRemaining = kLineFlashSeconds;
        // We still need to spawn the next piece so the view shows it as
        // upcoming once the animation finishes. We do it here so that the
        // game-over check below also runs immediately (matching original
        // behavior, where game-over could trigger before the line clear).
    }

    spawnNewPiece();
}

void Engine::spawnNewPiece() {
    state_.posX     = state_.field.width() / 2 - 2;
    state_.posY     = 0;
    state_.rotation = 0;
    state_.currentPiece = state_.nextPiece;
    state_.nextPiece    = pieceDist_(rng_);

    state_.gameOver = !state_.field.fits(state_.currentPiece, state_.rotation,
                                         state_.posX, state_.posY);
}

void Engine::awardSpecialIfNeeded() {
    const uint32_t milestone = state_.score / 1000;
    if (milestone > scoreMilestoneCounter_) {
        const uint32_t grown = milestone - scoreMilestoneCounter_;
        if (state_.special < 3) {
            const uint32_t room  = 3u - state_.special;
            const uint32_t added = std::min(room, grown);
            state_.special = static_cast<uint8_t>(state_.special + added);
        }
        scoreMilestoneCounter_ = milestone;
    }
}

}  // namespace tetris
