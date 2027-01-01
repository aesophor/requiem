// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_SHADE_H_
#define REQUIEM_UI_SHADE_H_

#include <string>

#include <axmol.h>
#include <ui/UIImageView.h>

namespace requiem {

class Shade final {
 public:
  Shade();

  // Let a line of text appear on top of the shade while it fades in.
  void showText(const std::string& text);
  inline bool hasText() const { return _hasText; }

  inline ax::ui::ImageView* getImageView() const { return _imageView; }

  static inline constexpr float kFadeInSec = .3f;
  static inline constexpr float kFadeOutSec = .65f;
  static inline constexpr float kHoldTextSec = 1.2f;  // how long the text stays once the screen is black

 private:
  ax::ui::ImageView* _imageView;
  bool _hasText{};
};

}  // namespace requiem

#endif  // REQUIEM_UI_SHADE_H_
