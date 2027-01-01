// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "ItemListView.h"

#include "Assets.h"
#include "Constants.h"
#include "character/Player.h"
#include "input/HotkeyManager.h"
#include "input/Keybindable.h"
#include "item/Item.h"
#include "item/Consumable.h"
#include "item/Furniture.h"
#include "item/MiscItem.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/Colorscheme.h"
#include "ui/hud/Notifications.h"
#include "ui/pause_menu/PauseMenu.h"
#include "ui/pause_menu/PauseMenuDialog.h"
#include "util/ds/SetVector.h"
#include "util/AxUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr int kVisibleItemCount = 5;
constexpr float kWidth = 290.0f;
constexpr float kHeight = 120.0f;
constexpr float kItemGapHeight = 25.0f;

constexpr float kDescLabelX = 5.0f;
constexpr float kDescLabelY = -132.0f;

constexpr char kUnequipText[] = "Unequip";
constexpr char kUnequipDesc[] = "Put it back into your bag.";
constexpr char kLeaveEmptyText[] = "Leave empty";
constexpr char kLeaveEmptyDesc[] = "Wear nothing here.";
constexpr char kNoItemsDesc[] = "Nothing here yet.";

}  // namespace

ItemListView::ItemListView(PauseMenu* pauseMenu)
    : ListView<Item*>{kVisibleItemCount, kWidth, kHeight, kItemGapHeight, kItemRegular, kItemHighlighted},
      _pauseMenu{pauseMenu},
      _descLabel{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)} {
  // _setObjectCallback is called at the end of ListView<T>::ListViewItem::setObject()
  // see ui/ListView.h
  _setObjectCallback = [this](ListViewItem* listViewItem, Item* item) {
    ui::ImageView* icon = listViewItem->getIcon();
    Label* label = listViewItem->getLabel();

    icon->loadTexture(item ? item->getIconPath().native() : kEmptyImage.native());
    ax_util::setAliasTexParameters(icon);
    label->setString(item ? item->getName() : _isShowingWornEquipment ? kUnequipText : kLeaveEmptyText);

    if (!item) {
      return;
    }

    // The amount doesn't include the one being worn.
    if (_isShowingWornEquipment && item == _objects[1]) {
      label->setString(item->getName() + " (equipped)");
      return;
    }

    // Display item amount if amount > 1
    label->setString(Notifications::toItemText(item->getName(), item->getAmount()));

    // Display consumable's hotkey (if defined).
    // Consumables are Keybindable, see item/Consumable.h
    Keybindable* keybindable = dynamic_cast<Keybindable*>(item);
    bool hasDefinedHotkey = keybindable && static_cast<bool>(keybindable->getHotkey());

    if (hasDefinedHotkey) {
      const string hotkey = HotkeyManager::getKeyName(keybindable->getHotkey());
      label->setString(string{label->getString()} + " [" + hotkey + "]");
    }
  };

  _descLabel->getFontAtlas()->setAliasTexParameters();
  _descLabel->setAnchorPoint({0, 1});
  _descLabel->setPosition({kDescLabelX, kDescLabelY});
  _descLabel->setWidth(kWidth - kDescLabelX * 2);
  _descLabel->enableWrap(true);
  _layout->addChild(_descLabel);
}

void ItemListView::confirm() {
  Item* item = getSelectedObject();
  if (!item) {
    return;
  }

  PauseMenuDialog* dialog = _pauseMenu->getDialog();
  const MiscItem* miscItem = dynamic_cast<MiscItem*>(item);
  const bool isUsable = item->getItemProfile().itemType != Item::Type::MISC || (miscItem && miscItem->isUsable());
  if (!isUsable && !item->isDisposable()) {
    dialog->showMessage("You should keep this.");
    return;
  }

  // The item may be gone by the time an option is chosen, so look for it again.
  auto find = [this, path = item->getItemProfile().jsonFilePath, type = item->getItemProfile().itemType]() {
    return findItem(path, type);
  };

  dialog->reset();
  dialog->setMessage("What would you like to do?");

  switch (item->getItemProfile().itemType) {
    case Item::Type::EQUIPMENT:
      dialog->setOption(0, true, "Equip", [this, find]() {
        if (auto equipment = dynamic_cast<Equipment*>(find())) {
          _pauseMenu->getPlayer()->equip(equipment);
        }
        _pauseMenu->update();
      });
      break;
    case Item::Type::CONSUMABLE:
      dialog->setOption(0, true, "Use", [this, find]() {
        if (auto consumable = dynamic_cast<Consumable*>(find())) {
          _pauseMenu->getPlayer()->useItem(consumable);
        }
        _pauseMenu->update();
      });
      break;
    case Item::Type::FURNITURE:
      dialog->setOption(0, true, "Place", [this, find]() {
        auto furniture = dynamic_cast<Furniture*>(find());
        if (!furniture) {
          _pauseMenu->update();
        } else if (_pauseMenu->getPlayer()->placeFurniture(furniture)) {
          _pauseMenu->close();
        } else {
          _pauseMenu->getDialog()->showMessage("You can place furniture at home.");
        }
      });
      break;
    case Item::Type::MISC:
      if (isUsable) {
        dialog->setOption(0, true, "Use", [this, cmds = miscItem->getUseCmds()]() {
          _pauseMenu->close();
          auto console = SceneManager::the().getCurrentScene<GameScene>()->getConsole();
          for (const auto& cmd : cmds) {
            console->executeCmd(cmd);
          }
        });
      }
      break;
    default:
      break;
  }

  if (item->isDisposable()) {
    dialog->setOption(1, true, "Discard", [this, find]() {
      if (Item* item = find()) {
        _pauseMenu->getPlayer()->discardItem(item, 1);
      }
      _pauseMenu->update();
    });
  }
  dialog->setOption(2, true, "Cancel");
  dialog->show();
}

Item* ItemListView::findItem(const fs::path& itemJsonFilePath, Item::Type itemType) const {
  for (Item* item : _pauseMenu->getPlayer()->getInventory()[itemType]) {
    if (item->getItemProfile().jsonFilePath == itemJsonFilePath) {
      return item;
    }
  }
  return nullptr;
}

void ItemListView::selectUp() {
  ListView<Item*>::selectUp();
  updateDesc();
}

void ItemListView::selectDown() {
  ListView<Item*>::selectDown();
  updateDesc();
}

void ItemListView::selectFirst() {
  ListView<Item*>::selectFirst();
  updateDesc();
}

void ItemListView::updateDesc() {
  const Item* item = getSelectedObject();
  _descLabel->setString(item ? item->getDesc() :
                        _objects.empty() ? kNoItemsDesc :
                        _isShowingWornEquipment ? kUnequipDesc : kLeaveEmptyDesc);
  _descLabel->setTextColor(_objects.empty() ? colorscheme::kGrey : colorscheme::kWhite);
}

void ItemListView::showItemsByType(Item::Type itemType) {
  // Show items of the specified type in ItemListView.
  _isShowingWornEquipment = false;
  setObjects(_pauseMenu->getPlayer()->getInventory()[itemType]);
  updateDesc();
}

void ItemListView::showEquipmentByType(Equipment::Type equipmentType) {
  const SetVector<Item*>& equipments = _pauseMenu->getPlayer()->getInventory()[Item::Type::EQUIPMENT];
  deque<Item*> objects(equipments.begin(), equipments.end());

  Character* character = _pauseMenu->getPlayer();
  Equipment* currentEquipment = character->getEquipmentSlots()[equipmentType];

  // Filter out any equipment other than the specified equipmentType. If the player carries
  // more of what's being worn, they are the same object (see Character::addItem), so show it once.
  objects.erase(std::remove_if(objects.begin(), objects.end(), [=](Item* i) {
    return i == currentEquipment ||
           dynamic_cast<Equipment*>(i)->getEquipmentProfile().equipmentType != equipmentType;
  }), objects.end());

  // Currently this method is only used for selecting equipment,
  // so here we're going to push_front two extra equipment.
  if (currentEquipment) {
    objects.push_front(currentEquipment);
  }
  objects.push_front(nullptr);  // unequip

  // Show equipments of the specified type in ItemListView.
  _isShowingWornEquipment = currentEquipment != nullptr;
  setObjects(objects);
  updateDesc();
}

}  // namespace requiem
