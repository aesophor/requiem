// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "StatusBar.h"

#include <algorithm>

#include "util/AxUtil.h"

using namespace std;
USING_NS_AX;

namespace requiem {

StatusBar::StatusBar(const string& leftPaddingImgPath,
                     const string& rightPaddingImgPath,
                     const string& statusBarImgPath,
                     const float maxLength,
                     const float numSecAutoHide)
    : _layout{ui::Layout::create()},
      _leftPaddingImg{ui::ImageView::create(leftPaddingImgPath)},
      _rightPaddingImg{ui::ImageView::create(rightPaddingImgPath)},
      _statusBarImg{ui::ImageView::create(statusBarImgPath)},
      _maxLength{maxLength},
      _numSecAutoHide{numSecAutoHide} {
  _leftPaddingImg->setAnchorPoint({0, 0});
  _rightPaddingImg->setAnchorPoint({0, 0});
  _statusBarImg->setAnchorPoint({0, 0});
  _statusBarImg->setScaleX(_maxLength);

  for (auto image : {_leftPaddingImg, _rightPaddingImg, _statusBarImg}) {
    ax_util::setAliasTexParameters(image);
  }

  _layout->setLayoutType(ui::Layout::Type::HORIZONTAL);
  _layout->addChild(_leftPaddingImg);
  _layout->addChild(_statusBarImg);
  _layout->addChild(_rightPaddingImg);
}

void StatusBar::update(const float delta) {
  if (_numSecAutoHide == _kNoAutoHide || !isVisible()) {
    return;
  }

  _autoHideTimer += delta;
  if (_autoHideTimer >= _numSecAutoHide) {
    setVisible(false);
    _autoHideTimer = 0.0f;
  }
}

void StatusBar::update(const int currentVal, const int fullVal) {
  const float length = fullVal > 0 ? _maxLength * std::clamp(currentVal, 0, fullVal) / fullVal : 0;
  _statusBarImg->setScaleX(length);
  _rightPaddingImg->setPositionX(_statusBarImg->getPositionX() + length);
  _rightPaddingImg->setVisible(length > 0);
}

}  // namespace requiem
