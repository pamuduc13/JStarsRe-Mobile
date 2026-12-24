// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstdint>

namespace JStarsColorPalette {

using SwatchSet = std::array<uint32_t, 4>;
struct ModelPalette { int id; SwatchSet colors; };

// Opaque colors sampled from the base model textures in native roster ID order.
inline constexpr std::array<ModelPalette, 52> ModelPalettes{{
    {  0, {0x1b191bff, 0xa53021ff, 0x314b52ff, 0x685a3cff}}, // Luffy: hair, jacket, shorts, sandals
    {  1, {0x262626ff, 0xbd6131ff, 0x393e39ff, 0x292c29ff}}, // Ace: hair, hat, shorts, boots
    {  2, {0x292a29ff, 0xb53031ff, 0x80262bff, 0x80262bff}}, // Hancock: hair, blouse, skirt, heels
    {  3, {0x9f9f9fff, 0xc8112bff, 0x682529ff, 0x2e2c2eff}}, // Akainu: cap, jacket, pants, shoes
    {  4, {0xc6ae10ff, 0x2e2d2eff, 0xa75300ff, 0x3c3739ff}}, // Naruto: hair, jacket, pants, sandals
    {  5, {0x212429ff, 0x625c6eff, 0x252429ff, 0x8f908fff}}, // Sasuke: hair, shirt, pants, sword
    {  6, {0x212021ff, 0x753439ff, 0x464556ff, 0x292939ff}}, // Madara: hair, armor, pants, sandals
    {  7, {0x1e1d1eff, 0xc35515ff, 0xb54910ff, 0x295778ff}}, // Goku: hair, gi, pants, boots
    {  8, {0x6b2c73ff, 0xb5b4b5ff, 0x868e89ff, 0x5d475dff}}, // Frieza: crown, eyes, skin, claws
    {  9, {0x262626ff, 0x7e8083ff, 0x364268ff, 0x7b7d81ff}}, // Vegeta: hair, armor, bodysuit, boots
    { 10, {0x202829ff, 0xad8e52ff, 0x23262eff, 0x23262eff}}, // Yusuke: hair, shirt, pants, shoes
    { 11, {0x292a29ff, 0x202020ff, 0x313e4eff, 0x21272cff}}, // Toguro: hair, eyes, jeans, shoes
    { 12, {0x292d39ff, 0x262431ff, 0x211e26ff, 0x706f70ff}}, // Hiei: hair, shirt, pants, sword
    { 13, {0x1b4c86ff, 0xb25b31ff, 0xb25b31ff, 0x31313cff}}, // Toriko: hair, top, pants, boots
    { 14, {0x911a4fff, 0x633821ff, 0x5f655dff, 0x36322eff}}, // Zebra: hair, shirt, pants, boots
    { 15, {0xa5670aff, 0x232223ff, 0x292929ff, 0x262626ff}}, // Ichigo: hair, robe, hakama, sword
    { 16, {0x492e23ff, 0xb1b2b1ff, 0xb1b2b1ff, 0x6e6957ff}}, // Aizen: hair, jacket, hakama, sword
    { 17, {0x292829ff, 0x2e7529ff, 0x2e7529ff, 0x236d21ff}}, // Gon: hair, jacket, shorts, boots
    { 18, {0x99979cff, 0x9c92acff, 0x44425aff, 0xb2d5f7ff}}, // Killua: hair, shirt, shorts, yo-yo
    { 22, {0x964115ff, 0x99223cff, 0x94969cff, 0x52252bff}}, // Kenshin: hair, jacket, hakama, scabbard
    { 23, {0x9c9586ff, 0x5d4c78ff, 0x363639ff, 0x686968ff}}, // Shishio: bandages, robe, pants, sword
    { 24, {0x443931ff, 0x949a94ff, 0x941808ff, 0x949a94ff}}, // Seiya: hair, armor, bodysuit, boots
    { 25, {0x312820ff, 0x263554ff, 0x393939ff, 0x4c3933ff}}, // Kenshiro: hair, vest, pants, boots
    { 26, {0x867665ff, 0x968054ff, 0x523c39ff, 0x333533ff}}, // Raoh: hair, armor, pants, boots
    { 27, {0x292421ff, 0x232431ff, 0x262636ff, 0x262636ff}}, // Oga & Baby Beel: hair, jacket, pants, shoes
    { 28, {0x96aabaff, 0xa1a4aaff, 0x2b2c2eff, 0x524b44ff}}, // Gintoki: hair, robe, pants, boots
    { 29, {0x332981ff, 0x1b425aff, 0x39557bff, 0x102d42ff}}, // Medaka: hair, jacket, skirt, shoes
    { 30, {0x212121ff, 0x235786ff, 0x265783ff, 0xa5866bff}}, // Ryotsu: hair, jacket, pants, sandals
    { 31, {0x49226dff, 0xaf0e10ff, 0x235b84ff, 0x203f65ff}}, // Arale & Gatchan: hair, shirt, overalls, shoes
    { 32, {0xcebe29ff, 0x262626ff, 0x4f1600ff, 0xc3b626ff}}, // Koro-sensei: head, robe, tie, tentacles
    { 33, {0xaf385aff, 0x3e7a5dff, 0x397c5dff, 0x966e44ff}}, // Saiki: hair, jacket, pants, shoes
    { 34, {0x292829ff, 0x31363fff, 0x2e323cff, 0x423c31ff}}, // Momotaro: hair, coat, pants, sandals
    { 35, {0xc6b826ff, 0x18398bff, 0x212021ff, 0x392818ff}}, // Bo-Bobo: hair, shirt, pants, boots
    { 36, {0x765641ff, 0x4c816bff, 0x3c473cff, 0x080d0aff}}, // Tsuna & Reborn: hair, jacket, pants, shoes
    { 37, {0xd6aa7bff, 0x8c220cff, 0xceba5aff, 0xa2a2a2ff}}, // Luckyman: head, suit, chest, boots
    { 38, {0x151515ff, 0x181410ff, 0xd68a00ff, 0xb28057ff}}, // Taro: hair, eyes, briefs, skin
    { 39, {0x313452ff, 0x394370ff, 0x575a60ff, 0x5d422bff}}, // Jonathan: hair, shirt, pants, boots
    { 40, {0x4a3429ff, 0x6a6344ff, 0x29555aff, 0x52514aff}}, // Joseph: hair, shirt, pants, boots
    { 41, {0x211e23ff, 0x909090ff, 0x262631ff, 0x232426ff}}, // Nūbē: hair, shirt, pants, shoes
    {200, {0x896b1eff, 0x18468eff, 0x18448bff, 0x212425ff}}, // Neuro: hair, jacket, pants, shoes
    {201, {0x262626ff, 0x262a33ff, 0x202631ff, 0x949aa5ff}}, // Kumagawa: hair, jacket, pants, screws
    {202, {0x232933ff, 0x262426ff, 0x262426ff, 0xaaaad0ff}}, // Rukia: hair, robe, hakama, sword
    {203, {0xec9c60ff, 0x94989fff, 0x215e9cff, 0x73411bff}}, // Chitoge: hair, blouse, skirt, shoes
    {204, {0xaa3942ff, 0x332c47ff, 0x948e94ff, 0x473852ff}}, // Hisoka: hair, vest, pants, boots
    {205, {0xad794aff, 0x2e2e2eff, 0x232123ff, 0xadaa9cff}}, // Edajima: head, robe, hakama, sandals
    {206, {0xbd3821ff, 0xac2234ff, 0xac2234ff, 0x524931ff}}, // Kagura & Sadaharu: hair, top, pants, shoes
    {207, {0xb2342eff, 0xadaea9ff, 0xadaea9ff, 0x313434ff}}, // Jaguar: hair, shirt, pants, shoes
    {209, {0x7898baff, 0xacacafff, 0xacacafff, 0x8e9094ff}}, // Kuroko: hair, jersey, shorts, sneakers
    {210, {0x42392bff, 0x8e9094ff, 0x36363cff, 0x7e5641ff}}, // Sket Dan: hair, shirt, shorts, sandals
    {211, {0xd67d9cff, 0xbdb77eff, 0x4e675aff, 0x4f341bff}}, // Lala: hair, blouse, skirt, shoes
    {212, {0xa2acb5ff, 0x181e21ff, 0x181e21ff, 0x181e21ff}}, // Allen: hair, jacket, pants, boots
    {213, {0xf1742bff, 0xce5521ff, 0x1e1615ff, 0x9c1c18ff}}, // Hinata: hair, jersey, shorts, sneakers
}};

} // namespace JStarsColorPalette
