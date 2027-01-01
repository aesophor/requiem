// Copyright (c) 2018-2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_TEXT_SHADOW_H_
#define REQUIEM_UI_TEXT_SHADOW_H_

#include <axmol.h>
#include <2d/Label.h>

namespace requiem::text_shadow {

// Keeps a label readable on top of the game world, e.g. white text in front of a bright sky.
// This changes neither the size nor the position of the label, and the shadow fades along with it.
inline void add(ax::Label* label) {
  label->enableShadow(ax::Color4B::BLACK, {1, -1});
}

}  // namespace requiem::text_shadow

#endif  // REQUIEM_UI_TEXT_SHADOW_H_
