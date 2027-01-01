// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "MainMenuScene.h"

#include <filesystem>

#include <axmol.h>

#include "Assets.h"
#include "Audio.h"
#include "gameplay/GameState.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/Colorscheme.h"
#include "ui/TextShadow.h"
#include "util/AxUtil.h"

using namespace std;
USING_NS_AX;

namespace requiem {

bool MainMenuScene::init() {
  if (!Scene::init()) {
    return false;
  }

  auto winSize = Director::getInstance()->getWinSize();

  // Initialize background ImageView.
  _background = ui::ImageView::create(string{requiem::assets::kUIDir / _kBackgroundFile});
  ax_util::setAliasTexParameters(_background);
  _background->setAnchorPoint({0, 0});
  addChild(_background);

  // Initialize the title.
  Label* titleLabel = Label::createWithTTF(_kTitleStr, string{assets::kTitleFont}, assets::kRegularFontSize);
  titleLabel->getFontAtlas()->setAliasTexParameters();
  text_shadow::add(titleLabel);
  titleLabel->setScale(_kTitleScale);
  titleLabel->setPosition(winSize.width / 2, winSize.height - _kTitleOffsetY);
  addChild(titleLabel);

  // Initialize labels.
  for (int i = 0; i < static_cast<int>(Option::SIZE); i++) {
    Label* label = Label::createWithTTF(string(_kOptionStr[i]), string{assets::kBoldFont}, assets::kRegularFontSize);
    label->getFontAtlas()->setAliasTexParameters();
    text_shadow::add(label);
    label->setPosition(winSize.width / 2, winSize.height / 2 + _kMenuOffsetY - _kMenuOptionGap * i);
    addChild(label);
    _labels.push_back(label);
  }

  // Initialize the label that tells why there's nothing to load.
  _messageLabel = Label::createWithTTF("", string{assets::kRegularFont}, assets::kRegularFontSize);
  _messageLabel->getFontAtlas()->setAliasTexParameters();
  text_shadow::add(_messageLabel);
  _messageLabel->setTextColor(colorscheme::kLightRed);
  _messageLabel->setPosition(winSize.width / 2, winSize.height / 2 + _kMenuOffsetY - _kMenuOptionGap * Option::SIZE);
  addChild(_messageLabel);

  // Initialize footer labels.
  Label* copyrightLabel = Label::createWithTTF(_kCopyrightStr, string{assets::kBoldFont}, assets::kRegularFontSize);
  copyrightLabel->setAnchorPoint({0.5, 0});
  copyrightLabel->setPosition(winSize.width / 2, copyrightLabel->getContentSize().height + _kFooterLabelPadding);
  text_shadow::add(copyrightLabel);
  addChild(copyrightLabel);

  Label* versionLabel = Label::createWithTTF(_kVersionStr, string{assets::kBoldFont}, assets::kRegularFontSize);
  versionLabel->setAnchorPoint({1, 0});
  versionLabel->setPosition(winSize.width - _kFooterLabelPadding, versionLabel->getContentSize().height + _kFooterLabelPadding);
  text_shadow::add(versionLabel);
  addChild(versionLabel);

  // Initialize InputManager.
  InputManager::the().activate(this);

  // Play main menu Bgm.
  Audio::the().playBgm(assets::kMainThemeBgm);

  schedule(AX_SCHEDULE_SELECTOR(MainMenuScene::update));
  return true;
}

void MainMenuScene::onEnter() {
  Scene::onEnter();

  // The player may be back from a game, which has been saved in the meantime.
  _canLoadGame = GameState::canLoad(GameState::kQuickSaveFilePath);
  select(_canLoadGame ? Option::LOAD_GAME : Option::NEW_GAME);
}

void MainMenuScene::select(const int index) {
  _current = index;
  _messageLabel->setString("");

  for (int i = 0; i < static_cast<int>(_labels.size()); i++) {
    const bool isDisabled = i == Option::LOAD_GAME && !_canLoadGame;
    _labels[i]->setTextColor(i == _current ? colorscheme::kLightRed : isDisabled ? colorscheme::kGrey : colorscheme::kWhite);
  }
}

void MainMenuScene::update(float) {
  handleInput();
}

void MainMenuScene::handleInput() {
  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_UP_ARROW)) {
    if (_current == 0) {
      return;
    }
    select(_current - 1);
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_DOWN_ARROW)) {
    if (_current == static_cast<int>(Option::SIZE) - 1) {
      return;
    }
    select(_current + 1);
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER)) {
    switch (static_cast<Option>(_current)) {
      case Option::NEW_GAME: {
        Audio::the().stopBgm();
        InputManager::the().deactivate();
        SceneManager::the().pushScene(GameScene::create());
        SceneManager::the().getCurrentScene<GameScene>()->startNewGame();
        break;
      }
      case Option::LOAD_GAME: {
        if (!GameState::canLoad(GameState::kQuickSaveFilePath)) {
          _messageLabel->setString(filesystem::exists(GameState::kQuickSaveFilePath) ? "The saved game can't be read."
                                                                                     : "There is no saved game.");
          break;
        }
        Audio::the().stopBgm();
        InputManager::the().deactivate();
        SceneManager::the().pushScene(GameScene::create());
        SceneManager::the().getCurrentScene<GameScene>()->loadGame(GameState::kQuickSaveFilePath);
        break;
      }
      case Option::EXIT:
        Director::getInstance()->end();
        break;
      default:
        break;
    }
  }
}

}  // namespace requiem
