// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "PauseMenu.h"

#include "Assets.h"
#include "Audio.h"
#include "input/InputManager.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/pause_menu/equipment/EquipmentPane.h"
#include "ui/pause_menu/inventory/InventoryPane.h"
#include "ui/pause_menu/option/OptionPane.h"
#include "ui/pause_menu/quest/QuestPane.h"
#include "ui/pause_menu/skill/SkillPane.h"
#include "ui/pause_menu/villagers/VillagerPane.h"
#include "util/AxUtil.h"
#include "util/Logger.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

const Vec2 kHeaderPanePos{50, 280};
const Vec2 kStatsPanePos{50, 240};
const Vec2 kDialogPos{50, 38};
const Vec2 kMainPanePos{230, 240};  // InventoryPane, EquipmentPane... etc

}  // namespace

PauseMenu::PauseMenu()
    : _layer{Layer::create()},
      _background{ui::ImageView::create(string{kPauseMenuBg})},
      _headerPane{std::make_unique<HeaderPane>(this)},
      _statsPane{std::make_unique<StatsPane>(this)},
      _dialog{std::make_unique<PauseMenuDialog>(this)} {
  // Scale the bg image to fill the entire visible area.
  const auto visibleSize = Director::getInstance()->getVisibleSize();
  _background->setScaleX(visibleSize.width / _background->getContentSize().width);
  _background->setScaleY(visibleSize.height / _background->getContentSize().height);
  _background->setAnchorPoint({0, 0});
  ax_util::setAliasTexParameters(_background);
  _background->setPosition({0, 0});
  _layer->addChild(_background, 0);

  // Initialize header (Inventory/Equipment/Skills/Quests/Villagers/Options).
  _headerPane->getLayout()->setPosition(kHeaderPanePos);
  _layer->addChild(_headerPane->getLayout());

  // Initialize StatsPane.
  _statsPane->getLayout()->setPosition(kStatsPanePos);
  _layer->addChild(_statsPane->getLayout());

  // Initialize PauseMenuDialog.
  _dialog->getLayout()->setPosition(kDialogPos);
  _dialog->setVisible(false);
  _layer->addChild(_dialog->getLayout());

  // Initialize Main Panes.
  initMainPane(0, make_unique<InventoryPane>(this));
  initMainPane(1, make_unique<EquipmentPane>(this));
  initMainPane(2, make_unique<SkillPane>(this));
  initMainPane(3, make_unique<QuestPane>(this));
  initMainPane(4, make_unique<VillagerPane>(this));
  initMainPane(5, make_unique<OptionPane>(this));

  // Show inventory pane by default.
  _panes.front()->setVisible(true);

  // By default, the PauseMenu should be invisible.
  _layer->setVisible(false);
}

void PauseMenu::updateControlHints() const {
  if (!isVisible()) {
    return;
  }

  const AbstractPane* pane = _dialog->isVisible() ? _dialog.get() : getCurrentPane();
  const auto profile = pane->getControlHintsProfile();

  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  if (controlHints->getCurrentProfile() != profile) {
    controlHints->switchToProfile(profile);
  }
}

void PauseMenu::initMainPane(int index, unique_ptr<AbstractPane> pane) {
  pane->setPosition(kMainPanePos);
  pane->setVisible(false);
  _layer->addChild(pane->getLayout());

  _panes[index] = std::move(pane);
}

void PauseMenu::update() {
  if (!getPlayer()) {
    return;
  }

  _statsPane->update();
  _panes[_headerPane->getCurrentIndex()]->update();
  updateControlHints();
}

void PauseMenu::handleInput() {
  if (_dialog->isVisible()) {
    _dialog->handleInput();
    return;
  }

  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_Q)) {
    show(static_cast<Pane>((getCurrentPaneIdx() + Pane::SIZE - 1) % Pane::SIZE));
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_E)) {
    show(static_cast<Pane>((getCurrentPaneIdx() + 1) % Pane::SIZE));
  }

  getCurrentPane()->handleInput();
  updateControlHints();
}

void PauseMenu::show(Pane pane) {
  getCurrentPane()->onLeave();
  getCurrentPane()->setVisible(false);
  _headerPane->select(static_cast<int>(pane));
  getCurrentPane()->setVisible(true);
  update();
}

Player* PauseMenu::getPlayer() const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  return gmMgr->getPlayer();
}

AbstractPane* PauseMenu::getCurrentPane() const {
  return _panes[_headerPane->getCurrentIndex()].get();
}

void PauseMenu::setVisible(bool visible) {
  if (visible == isVisible()) {
    return;
  }

  if (!visible) {
    // ESC leaves what's open inside of the menu first.
    if (_dialog->isVisible()) {
      _dialog->close();
    } else if (!getCurrentPane()->cancel()) {
      close();
    }
    return;
  }

  _layer->setVisible(true);
  static_cast<OptionPane*>(_panes[Pane::OPTIONS].get())->selectFirst();

  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  controlHints->pushProfile(getCurrentPane()->getControlHintsProfile());

  Audio::the().playSfx(kSfxOpenClosePauseMenu);
}

void PauseMenu::reset() {
  _dialog->close();
  for (const auto& pane : _panes) {
    pane->reset();
  }
  show(Pane::INVENTORY);
}

void PauseMenu::close() {
  if (!isVisible()) {
    return;
  }

  _dialog->close();
  getCurrentPane()->onLeave();
  _layer->setVisible(false);

  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  controlHints->popProfile();

  Audio::the().playSfx(kSfxOpenClosePauseMenu);
}

}  // namespace requiem
