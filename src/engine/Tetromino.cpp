#include "tetris/Tetromino.hpp"

namespace tetris {

const std::array<std::string, kTetrominoCount> kTetrominoes = {
    "..X...X...X...X.",  // Vertical bar
    ".X...X...XX.....",  // L shape
    "..X...X..XX.....",  // Inverted L shape
    ".X...XX...X.....",  // S shape
    "..X..XX..X......",  // Z shape
    "..X..XX...X.....",  // T shape
    ".....XX..XX.....",  // O shape
};

int Rotate(int px, int py, int rotation) {
    switch (rotation % 4) {
        case 0: return (py << 2) + px;          //   0 deg:  0  1  2  3
                                                //           4  5  6  7
                                                //           8  9 10 11
                                                //          12 13 14 15
        case 1: return 12 + py - (px << 2);     //  90 deg
        case 2: return 15 - (py << 2) - px;     // 180 deg
        case 3: return 3 - py + (px << 2);      // 270 deg
    }
    return 0;
}

}  // namespace tetris
