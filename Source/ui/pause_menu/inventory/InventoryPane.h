// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_PAUSE_MENU_INVENTORY_INVENTORY_PANE_H_
#define REQUIEM_UI_PAUSE_MENU_INVENTORY_INVENTORY_PANE_H_

#include <memory>
#include <string>
#include <vector>

#include <axmol.h>
#include <2d/Label.h>
#include <ui/UIImageView.h>

#include "item/Equipment.h"
#include "ui/TabView.h"
#include "ui/pause_menu/AbstractPane.h"
#include "ui/pause_menu/inventory/ItemListView.h"

namespace requiem {

class InventoryPane final : public AbstractPane {
 public:
  InventoryPane(PauseMenu* pauseMenu);
  virtual ~InventoryPane() = default;

  virtual void update() override;
  virtual void handleInput() override;
  virtual void reset() override;  // AbstractPane
  virtual ControlHints::Profile getControlHintsProfile() const override;  // AbstractPane
  virtual void onLeave() override;  // AbstractPane
  virtual bool cancel() override;  // AbstractPane

  // Let the player choose what to wear in the given slot, and then go back to EquipmentPane.
  void selectEquipment(Equipment::Type equipmentType);

 private:
  void setSelectingEquipment(bool isSelectingEquipment);

  ax::ui::ImageView* _background;
  std::unique_ptr<TabView> _tabView;
  std::unique_ptr<ItemListView> _itemListView;
  ax::Label* _selectingEquipmentLabel;  // takes the place of the tabs

  // These two variables are necessary when
  // the inventory pane is to select a equipment.
  bool _isSelectingEquipment{};
  Equipment::Type _selectingEquipmentType{};
};

}  // namespace requiem

#endif  // REQUIEM_UI_PAUSE_MENU_INVENTORY_INVENTORY_PANE_H_
