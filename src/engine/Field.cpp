#include "tetris/Field.hpp"

#include "tetris/Tetromino.hpp"

namespace tetris {

Field::Field() : width_(kFieldWidth), height_(kFieldHeight),
                 cells_(static_cast<size_t>(kFieldWidth) * kFieldHeight, 0) {
    // Borders: left/right walls + bottom floor. The top is left open so
    // pieces can spawn slightly above the visible area, matching the
    // original implementation.
    for (int x = 0; x < width_; ++x) {
        for (int y = 0; y < height_; ++y) {
            const bool isBorder = (x == 0) || (x == width_ - 1) || (y == height_ - 1);
            cells_[y * width_ + x] = isBorder ? kCellBorder : kCellEmpty;
        }
    }
}

bool Field::fits(int tetromino, int rotation, int posX, int posY) const {
    for (int px = 0; px < 4; ++px) {
        for (int py = 0; py < 4; ++py) {
            const int pi = Rotate(px, py, rotation);

            const int fx = posX + px;
            const int fy = posY + py;

            if (fx < 0 || fx >= width_)   continue;  // off-side: ignore
            if (fy < 0 || fy >= height_)  continue;  // off-top/bottom: ignore

            if (kTetrominoes[tetromino][pi] == 'X' &&
                cells_[fy * width_ + fx] != kCellEmpty) {
                return false;
            }
        }
    }
    return true;
}

void Field::lockPiece(int tetromino, int rotation, int posX, int posY) {
    for (int px = 0; px < 4; ++px) {
        for (int py = 0; py < 4; ++py) {
            if (kTetrominoes[tetromino][Rotate(px, py, rotation)] != 'X')
                continue;

            const int fx = posX + px;
            const int fy = posY + py;
            if (fx < 0 || fx >= width_)  continue;
            if (fy < 0 || fy >= height_) continue;

            cells_[fy * width_ + fx] = static_cast<uint8_t>(tetromino + 1);
        }
    }
}

std::vector<int> Field::markFullLines(int posY) {
    std::vector<int> lines;
    for (int py = 0; py < 4; ++py) {
        const int row = posY + py;
        if (row < 0 || row >= height_ - 1) continue;  // skip the bottom border

        bool full = true;
        for (int x = 1; x < width_ - 1; ++x) {
            if (cells_[row * width_ + x] == kCellEmpty) {
                full = false;
                break;
            }
        }
        if (full) {
            for (int x = 1; x < width_ - 1; ++x) {
                cells_[row * width_ + x] = kCellFlash;
            }
            lines.push_back(row);
        }
    }
    return lines;
}

void Field::clearLines(const std::vector<int>& lines) {
    for (int line : lines) {
        for (int x = 1; x < width_ - 1; ++x) {
            for (int y = line; y > 0; --y) {
                cells_[y * width_ + x] = cells_[(y - 1) * width_ + x];
            }
            cells_[x] = kCellEmpty;  // clear top row at column x
        }
    }
}

}  // namespace tetris
