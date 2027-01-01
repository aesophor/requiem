// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "DialogueMenu.h"

#include <algorithm>
#include <cmath>

#include "Assets.h"
#include "character/Npc.h"
#include "gameplay/DialogueManager.h"
#include "input/InputManager.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/Colorscheme.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

// The menu replaces the lower letterbox, see Subtitles::update(). It grows with the number of options.
constexpr float kMinHeight = 50.0f;  // without the control hints
constexpr float kControlHintsHeight = 24.0f;  // they have their own row below the options
constexpr float kPaddingY = 6.0f;
constexpr float kTextOffsetY = 2.0f;  // the glyphs are in the lower half of a label

}  // namespace

DialogueMenu::DialogueMenu()
    : _layer{Layer::create()},
      _background{ui::ImageView::create(string{kShade})},
      _title{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)},
      _dialogueListView{make_unique<DialogueListView>(this)} {
  _background->setAnchorPoint({0, 0});
  _background->setScaleX(Director::getInstance()->getWinSize().width);
  _background->setOpacity(kBgOpacity);
  _layer->addChild(_background, 0);

  _title->setAnchorPoint({0, 1});
  _title->setTextColor(colorscheme::kGrey);
  _title->getFontAtlas()->setAliasTexParameters();
  _layer->addChild(_title);

  _dialogueListView->getLayout()->setAnchorPoint({0, 0});
  _layer->addChild(_dialogueListView->getLayout());
  _layer->setVisible(false);
}

void DialogueMenu::setTitle(const string& title) {
  _title->setString(title);
}

void DialogueMenu::updatePosition() {
  constexpr float kRowHeight = DialogueListView::kItemGapHeight;
  const bool hasTitle = !_title->getString().empty();
  const int numRows = _dialogueListView->getVisibleItemCount() + (hasTitle ? 1 : 0);
  _background->setScaleY(getHeight(numRows));

  // Labels are positioned by their top-left corners.
  const float firstRowY = getFirstRowY(numRows, _dialogueListView->getTextHeight());
  const float firstOptionY = firstRowY - (hasTitle ? kRowHeight : 0);

  _dialogueListView->updatePosition();
  const Vec2 textPosition = _dialogueListView->getTextPosition();
  _dialogueListView->getLayout()->setPositionY(firstOptionY - textPosition.y);
  _title->setPosition(_dialogueListView->getLayout()->getPositionX() + textPosition.x, firstRowY);
}

float DialogueMenu::getHeight(const int numRows) {
  return kControlHintsHeight + std::max(kMinHeight, numRows * DialogueListView::kItemGapHeight + kPaddingY * 2);
}

float DialogueMenu::getFirstRowY(const int numRows, const float textHeight) {
  // Center the rows vertically above the control hints.
  const float centerY = (kControlHintsHeight + getHeight(numRows) + (numRows - 1) * DialogueListView::kItemGapHeight) / 2;
  return std::floor(centerY + textHeight / 2 + kTextOffsetY);
}

void DialogueMenu::updateControlHints() {
  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  const auto profile = controlHints->getCurrentProfile();
  const bool isShown = profile == ControlHints::Profile::DIALOGUE_MENU ||
                       profile == ControlHints::Profile::DIALOGUE_MENU_SINGLE;

  if (!_layer->isVisible()) {
    if (isShown) {
      controlHints->popProfile();
    }
    return;
  }

  // There's nothing to select if there's only one option.
  const auto newProfile = _dialogueListView->getVisibleItemCount() > 1 ? ControlHints::Profile::DIALOGUE_MENU
                                                                      : ControlHints::Profile::DIALOGUE_MENU_SINGLE;
  if (profile == ControlHints::Profile::GAME) {
    controlHints->pushProfile(newProfile);
    controlHints->setVisible(true);
  } else if (isShown && profile != newProfile) {
    controlHints->switchToProfile(newProfile);
  }
}

void DialogueMenu::handleInput() {
  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_UP_ARROW)) {
    _dialogueListView->selectUp();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_DOWN_ARROW)) {
    _dialogueListView->selectDown();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER)) {
    _dialogueListView->confirm();
  }
}

}  // namespace requiem
