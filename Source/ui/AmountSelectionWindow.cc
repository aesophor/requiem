// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "AmountSelectionWindow.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "Assets.h"
#include "character/Player.h"
#include "input/InputManager.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/AxUtil.h"
#include "util/StringUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr float kMarginLeft = 10.0f;
constexpr float kMarginRight = 10.0f;
constexpr float kMarginTop = 5.0f;
constexpr float kMarginBottom = 15.0f;
constexpr int kMinDigitCount = 3;

}  // namespace

AmountSelectionWindow::AmountSelectionWindow(const int maxAmount)
    : Window{},
      _contentBackground{ui::ImageView::create(string{kTextFieldBg})},
      _textField{"1"} {

  setTitle(string_util::format("How many? (1-%d)", maxAmount));
  Size windowSize = _titleLabel->getContentSize();
  windowSize.width = std::max(windowSize.width, _contentBackground->getContentSize().width);
  windowSize.height += _contentBackground->getContentSize().height;
  windowSize.width += kMarginLeft;
  windowSize.width += kMarginRight;
  windowSize.height += kMarginTop;
  windowSize.height += kMarginBottom;
  resize(windowSize);

  _contentBackground->setAnchorPoint({0, 1});
  const float fieldX = std::floor((_size.width - kMarginLeft - kMarginRight -
                                   _contentBackground->getContentSize().width) / 2);
  _contentBackground->setPosition({fieldX, 15});
  ax_util::setAliasTexParameters(_contentBackground);

  _contentLayout->setLayoutType(ui::Layout::Type::ABSOLUTE);
  _contentLayout->setAnchorPoint({0, 1});
  _contentLayout->addChild(_contentBackground, 0);

  // Place the text field
  _textField.setDigitsOnly(std::max(kMinDigitCount, static_cast<int>(std::to_string(maxAmount).size())));
  _textField.getLayout()->setPosition({fieldX + 5, 0});
  _contentLayout->addChild(_textField.getLayout(), 1);

  update(0);
}

AmountSelectionWindow::~AmountSelectionWindow() {
  if (_textField.isReceivingInput()) {
    _textField.setReceivingInput(false);
  }
}

void AmountSelectionWindow::update(const float delta) {
  _textField.update(delta);
}

void AmountSelectionWindow::handleInput() {

}

void AmountSelectionWindow::setVisible(bool visible) {
  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  if (!isVisible() && visible) {
    controlHints->pushProfile(ControlHints::Profile::CONFIRM_OR_CANCEL);
  } else if (isVisible() && !visible) {
    controlHints->popProfile();
  }

  Window::setVisible(visible);
}

}  // namespace requiem
