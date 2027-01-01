// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "VillagerPane.h"

#include "Assets.h"
#include "input/InputManager.h"
#include "util/AxUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

VillagerPane::VillagerPane(PauseMenu* pauseMenu)
    : AbstractPane{pauseMenu},
      _background{ui::ImageView::create(string{kInventoryBg})},
      _villagerListView{std::make_unique<VillagerListView>()} {
  _background->setAnchorPoint({0, 1});
  ax_util::setAliasTexParameters(_background);

  _layout->setLayoutType(ui::Layout::Type::ABSOLUTE);
  _layout->setAnchorPoint({0, 1});  // Make top-left (0, 0)
  _layout->addChild(_background);

  _villagerListView->getLayout()->setPosition({5, -5});
  _layout->addChild(_villagerListView->getLayout());
}

void VillagerPane::update() {
  _villagerListView->showMetVillagers();
}

void VillagerPane::reset() {
  _villagerListView->resetSelection();
}

void VillagerPane::handleInput() {
  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_UP_ARROW)) {
    _villagerListView->selectUp();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_DOWN_ARROW)) {
    _villagerListView->selectDown();
  }
}

}  // namespace requiem
