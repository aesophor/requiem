// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_COLORSCHEME_H_
#define REQUIEM_UI_COLORSCHEME_H_

#include <axmol.h>

namespace requiem::colorscheme {

// RGBA
inline const ax::Color4B kWhite = {0xff, 0xff, 0xff, 0xff};
inline const ax::Color4B kGrey = {0x93, 0x9b, 0xb0, 0xff};
inline const ax::Color4B kRed = {0xb0, 0x30, 0x60, 0xff};
inline const ax::Color4B kLightRed = {0xe8, 0x7a, 0x8c, 0xff};
inline const ax::Color4B kGold = {0xf5, 0xd0, 0x6c, 0xff};
inline const ax::Color4B kWindow = {0x41, 0x42, 0x5d, 0xff};  // the content of a window without its transparency

}  // namespace requiem::colorscheme

#endif // REQUIEM_UI_COLORSCHEME_H_
