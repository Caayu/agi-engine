#pragma once

#include "agi/core/Types.hpp"

namespace agi {

enum class Key : u16 {
    Unknown     = 0,
    Backspace   = 0x08,
    Tab         = 0x09,
    Enter       = 0x0D,
    Shift       = 0x10,
    Control     = 0x11,
    Alt         = 0x12,
    Escape      = 0x1B,
    Space       = 0x20,
    Home        = 0x24,
    Left        = 0x25,
    Up          = 0x26,
    Right       = 0x27,
    Down        = 0x28,

    Num0        = '0',
    Num1        = '1',
    Num2        = '2',
    Num3        = '3',
    Num4        = '4',
    Num5        = '5',
    Num6        = '6',
    Num7        = '7',
    Num8        = '8',
    Num9        = '9',

    A           = 'A',
    B           = 'B',
    C           = 'C',
    D           = 'D',
    E           = 'E',
    F           = 'F',
    G           = 'G',
    H           = 'H',
    I           = 'I',
    J           = 'J',
    K           = 'K',
    L           = 'L',
    M           = 'M',
    N           = 'N',
    O           = 'O',
    P           = 'P',
    Q           = 'Q',
    R           = 'R',
    S           = 'S',
    T           = 'T',
    U           = 'U',
    V           = 'V',
    W           = 'W',
    X           = 'X',
    Y           = 'Y',
    Z           = 'Z',

    F1          = 0x70,
    F2          = 0x71,
    F3          = 0x72,

    MaxKeys     = 256
};

enum class MouseButton : u8 {
    Left   = 0,
    Right  = 1,
    Middle = 2,
    Count  = 3
};

} // namespace agi
