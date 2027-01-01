// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "OptionPane.h"

#include <filesystem>
#include <vector>

#include "Assets.h"
#include "gameplay/GameState.h"
#include "input/InputManager.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/AxUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr int kMaxOptionCount = 3;

}  // namespace

OptionPane::OptionPane(PauseMenu* pauseMenu)
    : AbstractPane{pauseMenu},
      _background{ui::ImageView::create(string{kInventoryBg})},
      _options{kMaxOptionCount},
      _optionListView{std::make_unique<OptionListView>(pauseMenu)} {
  _layout->setLayoutType(ui::Layout::Type::ABSOLUTE);
  _layout->setAnchorPoint({0, 1}); // Make top-left (0, 0)

  _background->setAnchorPoint({0, 1});
  ax_util::setAliasTexParameters(_background);
  _layout->addChild(_background);

  // Place item list view.
  _optionListView->getLayout()->setPosition({5, -5});
  _layout->addChild(_optionListView->getLayout());

  // Define available Options.
  _options = {{
    {"Save Game", "This replaces your last save.", "Save your game?", "Save", [pauseMenu]() {
      const bool isSaved = GameState(GameState::kQuickSaveFilePath).save();
      pauseMenu->getDialog()->showMessage(isSaved ? "Game saved." : "The game can't be saved.");
    }},
    {"Load Game", "Go back to your last save.", "Load your last save?", "Load", [pauseMenu]() {
      if (GameState(GameState::kQuickSaveFilePath).load()) {
        pauseMenu->close();
      } else {
        pauseMenu->getDialog()->showMessage(filesystem::exists(GameState::kQuickSaveFilePath) ? "The saved game can't be read."
                                                                                              : "There is no saved game.");
      }
    }},
    {"Quit", "Go back to the main menu. Save your game first.", "Quit to the main menu?", "Quit", []() { SceneManager::the().getCurrentScene<GameScene>()->setActive(false); }},
  }};

  vector<Option*> options;
  for (auto& o : _options) {
    options.push_back(&o);
  }
  _optionListView->setObjects(options);
  _optionListView->selectFirst();
}


void OptionPane::update() {

}

void OptionPane::handleInput() {
  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_UP_ARROW)) {
    _optionListView->selectUp();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_DOWN_ARROW)) {
    _optionListView->selectDown();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER)) {
    _optionListView->confirm();
  }
}

}  // namespace requiem
