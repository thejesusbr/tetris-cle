#ifndef TETRIS_FIELD_HPP
#define TETRIS_FIELD_HPP

#include <cstdint>
#include <vector>

namespace tetris {

// Field cell encoding:
//   0     -> empty cell
//   1..7  -> locked piece of corresponding tetromino id + 1
//   8     -> a cell flagged for line-clear animation
//   9     -> immutable border
constexpr uint8_t kCellEmpty   = 0;
constexpr uint8_t kCellFlash   = 8;
constexpr uint8_t kCellBorder  = 9;

// Default playfield dimensions (including the 1-cell border on left, right
// and bottom). These are unchanged from the original implementation.
constexpr int kFieldWidth  = 12;
constexpr int kFieldHeight = 18;

class Field {
public:
    Field();

    int width()  const { return width_;  }
    int height() const { return height_; }

    uint8_t at(int x, int y) const { return cells_[y * width_ + x]; }
    void    set(int x, int y, uint8_t v) { cells_[y * width_ + x] = v; }

    const std::vector<uint8_t>& cells() const { return cells_; }

    // Returns true if the given tetromino can occupy (posX, posY) at the
    // specified rotation without colliding with locked cells or borders.
    // Cells of the tetromino that fall outside the field boundaries are
    // treated as free (matching the original behavior when a piece spawns
    // partially above the playfield).
    bool fits(int tetromino, int rotation, int posX, int posY) const;

    // Locks the given tetromino into the field, stamping each of its 'X'
    // cells with (tetromino + 1).
    void lockPiece(int tetromino, int rotation, int posX, int posY);

    // Scans the 4 rows occupied by the just-locked piece (starting at posY)
    // and marks every full line with `kCellFlash`. Returns the list of
    // y-coordinates of the lines that were flagged.
    std::vector<int> markFullLines(int posY);

    // Shifts the field downward to remove every row stored in `lines`.
    // The top row is filled with empty cells. Borders are preserved.
    void clearLines(const std::vector<int>& lines);

private:
    int width_;
    int height_;
    std::vector<uint8_t> cells_;
};

}  // namespace tetris

#endif  // TETRIS_FIELD_HPP
