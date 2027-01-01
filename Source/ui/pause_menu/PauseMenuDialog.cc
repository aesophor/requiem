// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "PauseMenuDialog.h"

#include <algorithm>
#include <cmath>

#include "Assets.h"
#include "input/InputManager.h"
#include "ui/Colorscheme.h"
#include "util/AxUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr uint8_t kShadeOpacity = 150;
constexpr float kMinWidth = 180.0f;
constexpr float kPaddingX = 24.0f;
constexpr float kHeight = 58.0f;
constexpr float kHeightWithoutOptions = 30.0f;
constexpr float kOptionsOffsetY = -30.0f;  // from the top of the window
constexpr float kOptionGap = 32.0f;

}  // namespace

PauseMenuDialog::PauseMenuDialog(PauseMenu* pauseMenu)
    : AbstractPane{pauseMenu},
      _shade{ui::ImageView::create(string{kShade})},
      _frame{std::make_unique<Frame>()} {
  const auto winSize = Director::getInstance()->getWinSize();
  _shade->setAnchorPoint({0, 0});
  _shade->setScaleX(winSize.width);
  _shade->setScaleY(winSize.height);
  _shade->setOpacity(kShadeOpacity);
  _layout->addChild(_shade);

  _frame->setOpaque(true);
  _frame->setVisible(true);
  _layout->addChild(_frame->getLayer());

  addOption("option1");
  addOption("option2");
  addOption("option3");
}

void PauseMenuDialog::update() {
  float optionsWidth = 0;
  int numOptions = 0;
  for (const auto& option : _options) {
    if (option->isVisible()) {
      optionsWidth += option->getTextWidth() + (numOptions > 0 ? kOptionGap : 0);
      numOptions++;
    }
  }

  _frame->resize(std::max(kMinWidth, std::max(_frame->getMessageWidth(), optionsWidth) + kPaddingX * 2),
                 numOptions > 0 ? kHeight : kHeightWithoutOptions);

  // Center the options below the message.
  const Vec2& framePos = _frame->getPosition();
  float nextX = framePos.x + (_frame->getSize().width - optionsWidth) / 2;
  for (const auto& option : _options) {
    if (option->isVisible()) {
      option->getLayout()->setPosition({std::round(nextX - option->getTextX()), framePos.y + kOptionsOffsetY});
      nextX += option->getTextWidth() + kOptionGap;
    }
  }

  // Resizing the frame has added its parts once more.
  _layout->setCameraMask(_layout->getCameraMask());
}

void PauseMenuDialog::handleInput() {
  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_LEFT_ARROW)) {
    selectLeft();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_RIGHT_ARROW)) {
    selectRight();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER)) {
    confirm();
  }
}

ControlHints::Profile PauseMenuDialog::getControlHintsProfile() const {
  const auto numOptions = std::count_if(_options.begin(), _options.end(), [](const auto& option) {
    return option->isVisible();
  });
  return numOptions == 0 ? ControlHints::Profile::PAUSE_MENU_DIALOG_PROMPT :
         numOptions == 1 ? ControlHints::Profile::PAUSE_MENU_DIALOG_MESSAGE :
                           ControlHints::Profile::PAUSE_MENU_DIALOG;
}

void PauseMenuDialog::selectLeft() {
  selectNextVisible(-1);
}

void PauseMenuDialog::selectRight() {
  selectNextVisible(1);
}

void PauseMenuDialog::selectNextVisible(int step) {
  for (int i = _current + step; i >= 0 && i < (int) _options.size(); i += step) {
    if (_options[i]->isVisible()) {
      _options[_current]->setSelected(false);
      _options[i]->setSelected(true);
      _current = i;
      return;
    }
  }
}

void PauseMenuDialog::confirm() {
  if (_options.size() == 0) {
    return;
  }
  // The handler may reuse this dialog, which replaces the handlers of its options.
  const auto handler = _options[_current]->getHandler();
  close();
  handler();
}

void PauseMenuDialog::reset() {
  setMessage("");
  _options[_current]->setSelected(false);
  for (auto& option : _options) {
    option->setVisible(false);
    option->setHandler([]() {});
  }
}

void PauseMenuDialog::setMessage(const string& message) const {
  _frame->setTitle(message);
}

void PauseMenuDialog::setOption(int index, bool visible, const string& text, const function<void ()>& handler) const {
  if (index < 0 || index >= 3) {
    return;
  }
  _options[index]->setVisible(visible);
  _options[index]->setText(text);
  _options[index]->setHandler(handler);
}

void PauseMenuDialog::show() {
  update();
  setVisible(true);
  _pauseMenu->updateControlHints();

  // Set the first visible option as selected.
  for (int i = 0; i < (int) _options.size(); i++) {
    if (_options[i]->isVisible()) {
      _options[i]->setSelected(true);
      _current = i;
      break;
    }
  }
}

void PauseMenuDialog::close() {
  // The handlers may refer to things which don't exist anymore the next time.
  reset();
  setVisible(false);
  _pauseMenu->updateControlHints();
}

void PauseMenuDialog::showMessage(const string& message) {
  reset();
  setMessage(message);
  setOption(2, true, "OK");
  show();
}

void PauseMenuDialog::addOption(const string& text, const function<void ()>& handler) {
  _options.push_back(std::make_unique<Option>(text, handler));
  _layout->addChild(_options.back()->getLayout());
  update();
  _options.front()->setSelected(true);
}

void PauseMenuDialog::clearOptions() {
  for (const auto& option : _options) {
    _layout->removeChild(option->getLayout());
  }
}

PauseMenuDialog::Option::Option(const string& text, const function<void ()>& handler)
    : _layout{ui::Layout::create()},
      _icon{ui::ImageView::create(string{kDialogueTriangle})},
      _label{Label::createWithTTF(text, string{kRegularFont}, kRegularFontSize)},
      _handler{handler} {
  _icon->setAnchorPoint({0, 1});
  _icon->setVisible(false);
  ax_util::setAliasTexParameters(_icon);

  _label->setAnchorPoint({0, 1});
  _label->getFontAtlas()->setAliasTexParameters();
  _label->setPositionX(_icon->getContentSize().width + _kIconLabelGap);

  _layout->setAnchorPoint({0, 1});
  _layout->addChild(_icon);
  _layout->addChild(_label);
  setSelected(false);
}

float PauseMenuDialog::Option::getTextX() const {
  return _label->getPositionX();
}

float PauseMenuDialog::Option::getTextWidth() const {
  return _label->getContentSize().width;
}

void PauseMenuDialog::Option::setSelected(bool selected) const {
  _icon->setVisible(selected);
  _label->setTextColor(selected ? colorscheme::kWhite : colorscheme::kGrey);
}

}  // namespace requiem
