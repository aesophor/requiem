// Copyright (c) 2018-2021 Marco Wang <m.aesophor@gmail.com>. All rights reserved.
#include "InventoryPane.h"

#include "Assets.h"
#include "Constants.h"
#include "character/Player.h"
#include "input/InputManager.h"
#include "map/GameMapManager.h"
#include "ui/hud/ControlHints.h"
#include "ui/pause_menu/PauseMenu.h"
#include "util/AxUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

InventoryPane::InventoryPane(PauseMenu* pauseMenu)
    : AbstractPane{pauseMenu},
      _background{ui::ImageView::create(string{kInventoryBg})},
      _tabView{make_unique<TabView>()},
      _itemListView{make_unique<ItemListView>(pauseMenu)},
      _selectingEquipmentLabel{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)} {
  _background->setAnchorPoint({0, 1});
  ax_util::setAliasTexParameters(_background);

  _layout->setLayoutType(ui::Layout::Type::ABSOLUTE);
  _layout->setAnchorPoint({0, 1});  // Make top-left (0, 0)
  _layout->addChild(_background);

  // Place item category tabs.
  _tabView->addTab("EQUIP");
  _tabView->addTab("USE");
  _tabView->addTab("MISC");
  _tabView->addTab("HOME");
  _tabView->selectTab(0);
  _layout->addChild(_tabView->getLayout());

  _selectingEquipmentLabel->getFontAtlas()->setAliasTexParameters();
  _selectingEquipmentLabel->setAnchorPoint({0, 0.5f});
  _selectingEquipmentLabel->setPosition({10, 8});
  _selectingEquipmentLabel->setVisible(false);
  _layout->addChild(_selectingEquipmentLabel);

  // Place item list view.
  _itemListView->getLayout()->setPosition({5, -5});
  _layout->addChild(_itemListView->getLayout());
}

void InventoryPane::update() {
  if (_isSelectingEquipment) {
    _itemListView->showEquipmentByType(_selectingEquipmentType);
    return;
  }

  Item::Type selectedItemType = static_cast<Item::Type>(_tabView->getSelectedTab()->getIndex());
  _itemListView->showItemsByType(selectedItemType);
}

ControlHints::Profile InventoryPane::getControlHintsProfile() const {
  return _isSelectingEquipment ? ControlHints::Profile::PAUSE_MENU_CHOOSE :
         _itemListView->getObjects().empty() ? ControlHints::Profile::PAUSE_MENU_TABS :
                                               ControlHints::Profile::PAUSE_MENU_TABS_CONFIRM;
}

void InventoryPane::onLeave() {
  setSelectingEquipment(false);
}

bool InventoryPane::cancel() {
  if (!_isSelectingEquipment) {
    return false;
  }
  _pauseMenu->show(PauseMenu::Pane::EQUIPMENT);
  return true;
}

void InventoryPane::reset() {
  _tabView->selectTab(0);
  _itemListView->resetSelection();
}

void InventoryPane::handleInput() {
  // There are no tabs to switch between while an equipment is being selected.
  if (!_isSelectingEquipment && IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_LEFT_ARROW)) {
    _tabView->selectPrev();
    update();
  } else if (!_isSelectingEquipment && IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_RIGHT_ARROW)) {
    _tabView->selectNext();
    update();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_UP_ARROW)) {
    _itemListView->selectUp();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_DOWN_ARROW)) {
    _itemListView->selectDown();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER)) {
    if (!_isSelectingEquipment) {
      _itemListView->confirm();
    } else {
      // If currently the inventory pane is in equipment selection mode,
      // get the selected item, and set it as the new equipment.
      Equipment* equipment = dynamic_cast<Equipment*>(_itemListView->getSelectedObject());
      Player* player = _pauseMenu->getPlayer();
      if (!equipment) {
        player->unequip(_selectingEquipmentType);
      } else if (equipment != player->getEquipmentSlots()[_selectingEquipmentType]) {
        player->equip(equipment);
      }

      // Go back to equipment pane.
      _pauseMenu->show(PauseMenu::Pane::EQUIPMENT);
    }
  }
}

void InventoryPane::selectEquipment(Equipment::Type equipmentType) {
  // Switch into equipment selection mode, which shows only the corresponding equipment type.
  _pauseMenu->show(PauseMenu::Pane::INVENTORY);
  _selectingEquipmentType = equipmentType;
  _selectingEquipmentLabel->setString("Choose: " + Equipment::kEquipmentTypeStr[equipmentType]);
  setSelectingEquipment(true);

  _pauseMenu->update();
  _itemListView->selectFirst();
}

void InventoryPane::setSelectingEquipment(bool isSelectingEquipment) {
  _isSelectingEquipment = isSelectingEquipment;
  _selectingEquipmentLabel->setVisible(isSelectingEquipment);
  _tabView->getLayout()->setVisible(!isSelectingEquipment);
}

}  // namespace requiem
