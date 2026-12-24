// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace JStarsEffortCounter {
struct CounterMove {
    int action{-1};
    int group{-1};
    int animation{-1};
};

// These group numbers are action-bank groups. The model's entry selector
// is a separate index and must resolve to the listed group before playback.
constexpr CounterMove MoveFor(int character) {
    switch (character) {
    case 0: return {35, 2, 119};  // Luffy
    case 1: return {37, 2, 125};  // Ace
    case 2: return {35, 2, 119};  // Hancock
    case 3: return {88, 2, 302};  // Akainu, grounded Meigou release
    case 4: return {131, 2, 351}; // Naruto, base Guard + Triangle
    case 5: return {131, 2, 336}; // Sasuke
    case 6: return {35, 2, 119};  // Madara
    case 7: return {90, 3, 342};  // Goku, counter success entry
    case 8: return {35, 2, 353};  // Frieza, grounded immediate strike
    case 9: return {35, 2, 324};  // Vegeta, grounded immediate strike
    case 10: return {37, 2, 125}; // Yusuke
    case 11: return {90, 3, 313}; // Younger Toguro, first post-trigger attack
    case 12: return {35, 2, 119}; // Hiei
    case 13: return {131, 2, 328}; // Toriko
    case 14: return {38, 2, 128}; // Zebra
    case 15: return {26, 2, 92};  // Ichigo
    case 16: return {131, 1, 329}; // Aizen, stab from the successful grab
    case 17: return {35, 2, 119}; // Gon
    case 18: return {89, 12, 308}; // Killua, first animation after releasing Circle
    case 22: return {41, 1, 136}; // Kenshin, running R2 + Square, including its strike
    case 23: return {26, 2, 92};  // Shishio
    case 24: return {37, 2, 125}; // Seiya
    case 25: return {131, 2, 319}; // Kenshiro
    case 26: return {35, 2, 119}; // Raoh
    case 27: return {41, 2, 137}; // Oga
    case 28: return {131, 1, 335}; // Gintoki, kick from the successful grab
    case 29: return {37, 2, 125}; // Medaka
    case 30: return {24, 2, 86};  // Ryotsu
    case 31: return {131, 2, 327}; // Arale
    case 32: return {26, 2, 92};  // Koro-sensei
    case 33: return {35, 2, 119}; // Saiki
    case 34: return {36, 2, 122}; // Momotaro
    case 35: return {25, 2, 89};  // Bo-bobo
    case 36: return {38, 2, 128}; // Tsuna
    case 37: return {90, 8, 326}; // Lucky Man, grounded Lucky Punch
    case 38: return {27, 2, 95};  // Taro Yamada
    case 39: return {25, 2, 89};  // Jonathan
    case 40: return {26, 2, 334}; // Joseph
    case 41: return {26, 2, 92};  // Nube
    default: return {};
    }
}
}
