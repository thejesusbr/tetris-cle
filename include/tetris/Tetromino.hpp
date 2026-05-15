#ifndef TETRIS_TETROMINO_HPP
#define TETRIS_TETROMINO_HPP

#include <array>
#include <string>

namespace tetris {

// Number of distinct tetromino shapes.
constexpr int kTetrominoCount = 7;

// Each tetromino is encoded as a 4x4 grid stored row-major in a 16-char string.
// 'X' marks a filled cell, '.' marks an empty cell.
extern const std::array<std::string, kTetrominoCount> kTetrominoes;

// Translates a (px, py) coordinate inside a 4x4 tetromino grid into the
// corresponding linear index after applying `rotation` quarter-turns clockwise.
// Returning the index (instead of mutating the shape) keeps the original
// patterns immutable and avoids allocating rotated copies.
int Rotate(int px, int py, int rotation);

}  // namespace tetris

#endif  // TETRIS_TETROMINO_HPP
