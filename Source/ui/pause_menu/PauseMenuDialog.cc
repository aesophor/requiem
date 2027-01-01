// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "PauseMenuDialog.h"

#include <algorithm>
#include <cmath>

#include "Assets.h"
#include "input/InputManager.h"
#include "ui/TableLayout.h"
#include "util/AxUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr float kRightX = 480.0f;  // where the panes of the pause menu end
constexpr float kOptionGap = 15.0f;

}  // namespace

PauseMenuDialog::PauseMenuDialog(PauseMenu* pauseMenu)
    : AbstractPane{pauseMenu, TableLayout::create()},
    _message{Label::createWithTTF("", string{kBoldFont}, kRegularFontSize)} {
  _message->setAnchorPoint({0, 1});
  _message->getFontAtlas()->setAliasTexParameters();
  _layout->addChild(_message);

  addOption("option1");
  addOption("option2");
  addOption("option3");
}

void PauseMenuDialog::update() {
  // Automatically position the options :-)
  float optionWidth = 0;
  for (const auto& option : _options) {
    if (option->isVisible()) {
      optionWidth = std::max(optionWidth, option->getWidth());
    }
  }

  // The last one ends at `kRightX`.
  float nextX = -1;

  for (int i = static_cast<int>(_options.size()) - 1; i >= 0; i--) {
    if (!_options[i]->isVisible()) {
      continue;
    }
    Option* option = _options[i].get();
    nextX = nextX < 0 ? std::round(kRightX - option->getWidth()) : nextX - std::round(optionWidth + kOptionGap);
    option->getLayout()->setPositionX(nextX);
  }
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
  _message->setString(message);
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
      _label{Label::createWithTTF(text, string{kBoldFont}, kRegularFontSize)},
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
}

float PauseMenuDialog::Option::getWidth() const {
  return _icon->getContentSize().width + _kIconLabelGap + _label->getContentSize().width;
}

}  // namespace requiem
