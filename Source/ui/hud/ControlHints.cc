// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "ControlHints.h"

#include <algorithm>
#include <cassert>
#include <cmath>

#include "Assets.h"
#include "ui/TextShadow.h"
#include "util/AxUtil.h"
#include "util/KeyCodeUtil.h"
#include "util/Logger.h"

#define CONTROL_HINTS_Y 30
#define CONTROL_HINTS_RIGHT_PADDING_X 64
#define CONTROL_HINTS_PAUSE_MENU_RIGHT_PADDING_X 58  // ends where the panes of the pause menu end
#define CONTROL_HINTS_MAX_ITEMS 4

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

const vector<EventKeyboard::KeyCode> kPageKeys{EventKeyboard::KeyCode::KEY_CAPITAL_Q, EventKeyboard::KeyCode::KEY_CAPITAL_E};
const vector<EventKeyboard::KeyCode> kLeftRightKeys{EventKeyboard::KeyCode::KEY_LEFT_ARROW, EventKeyboard::KeyCode::KEY_RIGHT_ARROW};
const vector<EventKeyboard::KeyCode> kUpDownKeys{EventKeyboard::KeyCode::KEY_UP_ARROW, EventKeyboard::KeyCode::KEY_DOWN_ARROW};
const vector<EventKeyboard::KeyCode> kActKeys{EventKeyboard::KeyCode::KEY_ENTER};
const vector<EventKeyboard::KeyCode> kLeaveKeys{EventKeyboard::KeyCode::KEY_ESCAPE};

// What the GAME profile shows from left to right. Anything else comes first.
constexpr array<EventKeyboard::KeyCode, 4> kGameKeysOrder{
  EventKeyboard::KeyCode::KEY_CAPITAL_E,
  EventKeyboard::KeyCode::KEY_CAPITAL_F,
  EventKeyboard::KeyCode::KEY_CAPITAL_B,
  EventKeyboard::KeyCode::KEY_CAPITAL_Z,
};

int getGameKeysRank(const vector<EventKeyboard::KeyCode>& keyCodes) {
  const auto it = std::find(kGameKeysOrder.begin(), kGameKeysOrder.end(), keyCodes.front());
  return it != kGameKeysOrder.end() ? static_cast<int>(it - kGameKeysOrder.begin()) : -1;
}

// The options of a dialogue are more important than the control hints below them.
constexpr float kBelowDialogueOffsetY = -8.0f;
constexpr uint8_t kBelowDialogueOpacity = 150;

bool isBelowDialogue(const ControlHints::Profile profile) {
  return profile == ControlHints::Profile::DIALOGUE_MENU ||
         profile == ControlHints::Profile::DIALOGUE_MENU_SINGLE;
}

bool isInPauseMenu(const ControlHints::Profile profile) {
  return profile == ControlHints::Profile::PAUSE_MENU ||
         profile == ControlHints::Profile::PAUSE_MENU_CONFIRM ||
         profile == ControlHints::Profile::PAUSE_MENU_TABS ||
         profile == ControlHints::Profile::PAUSE_MENU_TABS_CONFIRM ||
         profile == ControlHints::Profile::PAUSE_MENU_CHOOSE ||
         profile == ControlHints::Profile::PAUSE_MENU_DIALOG ||
         profile == ControlHints::Profile::PAUSE_MENU_DIALOG_MESSAGE ||
         profile == ControlHints::Profile::PAUSE_MENU_DIALOG_PROMPT;
}

}  // namespace

ControlHints::ControlHints()
    : _layer{Layer::create()},
      _currentProfileStack{{ControlHints::Profile::GAME}} {
  _layer->setPositionY(CONTROL_HINTS_Y);

  // Install Control Hints presets. Their order is: the keys to move with, the key to act, the key to leave.
  _profiles[ControlHints::Profile::PAUSE_MENU] = {
    {kPageKeys, "Page"},
    {kLeaveKeys, "Close"},
  };

  _profiles[ControlHints::Profile::PAUSE_MENU_CONFIRM] = {
    {kPageKeys, "Page"},
    {kActKeys, "Confirm"},
    {kLeaveKeys, "Close"},
  };

  _profiles[ControlHints::Profile::PAUSE_MENU_TABS] = {
    {kPageKeys, "Page"},
    {kLeftRightKeys, "Tab"},
    {kLeaveKeys, "Close"},
  };

  _profiles[ControlHints::Profile::PAUSE_MENU_TABS_CONFIRM] = {
    {kPageKeys, "Page"},
    {kLeftRightKeys, "Tab"},
    {kActKeys, "Confirm"},
    {kLeaveKeys, "Close"},
  };

  _profiles[ControlHints::Profile::PAUSE_MENU_CHOOSE] = {
    {kUpDownKeys, "Select"},
    {kActKeys, "Confirm"},
    {kLeaveKeys, "Cancel"},
  };

  // The dialog has a "Cancel" option, so ESC isn't listed.
  _profiles[ControlHints::Profile::PAUSE_MENU_DIALOG] = {
    {kLeftRightKeys, "Select"},
    {kActKeys, "Confirm"},
  };

  _profiles[ControlHints::Profile::PAUSE_MENU_DIALOG_MESSAGE] = {
    {kActKeys, "Confirm"},
  };

  _profiles[ControlHints::Profile::PAUSE_MENU_DIALOG_PROMPT] = {
    {{EventKeyboard::KeyCode::KEY_LEFT_SHIFT, EventKeyboard::KeyCode::KEY_LEFT_CTRL, EventKeyboard::KeyCode::KEY_CAPITAL_X, EventKeyboard::KeyCode::KEY_CAPITAL_C, EventKeyboard::KeyCode::KEY_CAPITAL_V},
     "Assign"},
    {kLeaveKeys, "Cancel"},
  };

  _profiles[ControlHints::Profile::TRADE] = {
    {kPageKeys, "Switch"},
    {kLeftRightKeys, "Tab"},
    {kActKeys, "Confirm"},
    {kLeaveKeys, "Close"},
  };

  _profiles[ControlHints::Profile::TRADE_EMPTY] = {
    {kPageKeys, "Switch"},
    {kLeftRightKeys, "Tab"},
    {kLeaveKeys, "Close"},
  };

  _profiles[ControlHints::Profile::CONFIRM_OR_CANCEL] = {
    {kActKeys, "Confirm"},
    {kLeaveKeys, "Cancel"},
  };

  _profiles[ControlHints::Profile::CHOICE] = {
    {kUpDownKeys, "Select"},
    {kActKeys, "Confirm"},
    {kLeaveKeys, "Cancel"},
  };

  _profiles[ControlHints::Profile::DIALOGUE_MENU] = {
    {kUpDownKeys, "Select"},
    {kActKeys, "Confirm"},
  };

  _profiles[ControlHints::Profile::DIALOGUE_MENU_SINGLE] = {
    {kActKeys, "Confirm"},
  };

  _profiles[ControlHints::Profile::GIFT] = {
    {kUpDownKeys, "Select"},
    {kActKeys, "Give"},
    {kLeaveKeys, "Cancel"},
  };

  _profiles[ControlHints::Profile::GIFT_EMPTY] = {
    {kLeaveKeys, "Cancel"},
  };

  _profiles[ControlHints::Profile::COOKING] = {
    {kUpDownKeys, "Select"},
    {kActKeys, "Cook"},
    {kLeaveKeys, "Close"},
  };

  _profiles[ControlHints::Profile::DECORATE_SELECT] = {
    {kLeftRightKeys, "Select"},
    {kActKeys, "Move"},
    {{EventKeyboard::KeyCode::KEY_CAPITAL_X}, "Put away"},
    {kLeaveKeys, "Close"},
  };

  _profiles[ControlHints::Profile::DECORATE_SELECT_FIXED] = {
    {kLeftRightKeys, "Select"},
    {kActKeys, "Move"},
    {kLeaveKeys, "Close"},
  };

  _profiles[ControlHints::Profile::DECORATE_HOLD_FLOOR] = {
    {kLeftRightKeys, "Move"},
    {{EventKeyboard::KeyCode::KEY_CAPITAL_F}, "Flip"},
    {kActKeys, "Place"},
    {kLeaveKeys, "Cancel"},
  };

  _profiles[ControlHints::Profile::DECORATE_HOLD_WALL] = {
    {{EventKeyboard::KeyCode::KEY_LEFT_ARROW, EventKeyboard::KeyCode::KEY_RIGHT_ARROW, EventKeyboard::KeyCode::KEY_UP_ARROW, EventKeyboard::KeyCode::KEY_DOWN_ARROW},
     "Move"},
    {{EventKeyboard::KeyCode::KEY_CAPITAL_F}, "Flip"},
    {kActKeys, "Place"},
    {kLeaveKeys, "Cancel"},
  };

  for (const auto profile : {ControlHints::Profile::DIALOGUE_MENU, ControlHints::Profile::DIALOGUE_MENU_SINGLE}) {
    for (const auto& hint : _profiles[profile]) {
      for (auto child : hint.getLayout()->getChildren()) {
        child->setOpacity(kBelowDialogueOpacity);
      }
    }
  }

  for (auto profile : _profiles) {
    for (auto& hint : profile) {
      hint.getLayout()->setVisible(false);
      _layer->addChild(hint.getLayout());
    }
  }
}

ControlHints::Profile ControlHints::getCurrentProfile() const {
  return _currentProfileStack.top();
}

void ControlHints::switchToProfile(ControlHints::Profile profile) {
  popProfile();
  pushProfile(profile);
}

void ControlHints::pushProfile(ControlHints::Profile profile) {
  hideAll();
  _currentProfileStack.push(profile);
  showAll();
}

void ControlHints::popProfile() {
  hideAll();
  _currentProfileStack.pop();
  showAll();
}

bool ControlHints::isShown(const vector<EventKeyboard::KeyCode>& keyCodes) {
  const auto& hints = _profiles[ControlHints::Profile::GAME];

  return std::find_if(hints.begin(),
                      hints.end(),
                      [keyCodes](const ControlHints::Hint& hint) {
                          return keyCodes == hint.getKeyCodes();
                      }) != hints.end();
}

void ControlHints::insert(const vector<EventKeyboard::KeyCode>& keyCodes,
                          const string& text,
                          const Color4B& textColor) {
  auto& hints = _profiles[ControlHints::Profile::GAME];

  if (hints.size() >= CONTROL_HINTS_MAX_ITEMS) {
    VGLOG(LOG_WARN, "Unable to add more control hints! Currently have %d.",
          CONTROL_HINTS_MAX_ITEMS);
    return;
  }

  if (isShown(keyCodes)) {
    return;
  }

  // Keep them in the same order, no matter which one has come first.
  const auto it = std::find_if(hints.begin(), hints.end(), [&keyCodes](const ControlHints::Hint& hint) {
    return getGameKeysRank(hint.getKeyCodes()) > getGameKeysRank(keyCodes);
  });
  const auto inserted = hints.insert(it, {keyCodes, text, textColor});
  inserted->getLayout()->setVisible(getCurrentProfile() == ControlHints::Profile::GAME);
  _layer->addChild(inserted->getLayout());
  _layer->setCameraMask(_layer->getCameraMask());

  normalize();
}

void ControlHints::remove(const vector<EventKeyboard::KeyCode>& keyCodes) {
  auto& hints = _profiles[ControlHints::Profile::GAME];

  if (hints.empty()) {
    return;
  }

  hints.erase(std::remove_if(hints.begin(),
                             hints.end(),
                             [this, keyCodes](const ControlHints::Hint& hint) {
                                 return keyCodes == hint.getKeyCodes() &&
                                   (_layer->removeChild(hint.getLayout()), true);
                             }),
               hints.end());

  normalize();
}

void ControlHints::normalize() {
  auto& hints = getCurrentProfileHints();

  if (hints.empty()) {
    return;
  }

  const auto& winSize = Director::getInstance()->getWinSize();
  float nextX = winSize.width - (isInPauseMenu(getCurrentProfile()) ? CONTROL_HINTS_PAUSE_MENU_RIGHT_PADDING_X
                                                                    : CONTROL_HINTS_RIGHT_PADDING_X);

  for (int i = static_cast<int>(hints.size()) - 1; i >= 0; i--) {
    nextX -= hints[i].getContentSize().width;
    nextX -= _kHintGap;
    hints[i].getLayout()->setPosition({std::round(nextX), isBelowDialogue(getCurrentProfile()) ? kBelowDialogueOffsetY : 0});
  }
}

void ControlHints::showAll() {
  for (auto& hint : getCurrentProfileHints()) {
    hint.getLayout()->setVisible(true);
  }

  normalize();
}

void ControlHints::hideAll() {
  for (auto& hint : getCurrentProfileHints()) {
    hint.getLayout()->setVisible(false);
  }
}

vector<ControlHints::Hint>& ControlHints::getCurrentProfileHints() {
  return _profiles.at(_currentProfileStack.top());
}

ControlHints::Hint::Hint(const vector<EventKeyboard::KeyCode>& keyCodes,
                         const string& text,
                         const Color4B& textColor)
    : _layout(ui::Layout::create()),
      _icons(keyCodes.size()),
      _label(Label::createWithTTF(text, string{kRegularFont}, kRegularFontSize)),
      _keyCodes(keyCodes) {

  assert(!keyCodes.empty());
  _layout->setLayoutType(ui::Layout::Type::HORIZONTAL);

  float nextX = 0;
  for (size_t i = 0; i < keyCodes.size(); i++) {
    // Example: Texture/ui/control_hints/E.png
    std::string iconFileName = keycode_util::keyCodeToString(keyCodes.at(i)) + ".png";
    const fs::path iconPath = kControlHintsDir / iconFileName;

    _icons[i] = ui::ImageView::create(iconPath.native());
    _icons[i]->setAnchorPoint({0, 1});
    _icons[i]->setPositionX(nextX);
    nextX += _icons[i]->getContentSize().width;
    ax_util::setAliasTexParameters(_icons[i]);
    
    _layout->addChild(_icons[i]);
  }

  _label->setAnchorPoint({0, 1});
  _label->setTextColor(textColor);
  text_shadow::add(_label);
  _label->setPositionX(nextX + _kIconLabelGap);
  _label->getFontAtlas()->setAliasTexParameters();
  _layout->addChild(_label);
}

Size ControlHints::Hint::getContentSize() const {
  Size ret(0, 0);

  for (auto icon : _icons) {
    const Size& iconSize = icon->getContentSize();
    ret.width += iconSize.width;
    ret.height = std::max(ret.height, iconSize.height);
  }

  const Size& labelSize = _label->getContentSize();
  ret.width += labelSize.width;
  ret.height = std::max(ret.height, labelSize.height);
  return ret;
}

}  // namespace requiem
