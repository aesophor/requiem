// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_GIFT_GIFT_WINDOW_H_
#define REQUIEM_UI_GIFT_GIFT_WINDOW_H_

#include <deque>
#include <memory>
#include <vector>

#include <axmol.h>
#include <2d/Label.h>
#include <ui/UIImageView.h>

#include "item/Item.h"
#include "ui/ListView.h"
#include "ui/Window.h"

namespace requiem {

class Npc;
class Player;

// Lets the player pick one item from the inventory as a gift for a villager.
// The dialogue with the villager waits in the meantime. ESC leads back to its options.
class GiftWindow final : public Window {
 public:
  GiftWindow(Player* player, Npc* npc);
  virtual ~GiftWindow() override = default;

  virtual void update(const float) override {}  // Window
  virtual void handleInput() override;  // Window
  virtual void setVisible(bool visible) override;  // Window

  inline const std::deque<Item*>& getItems() const { return _giftListView->getObjects(); }
  inline const Item* getSelectedItem() const { return _giftListView->getSelectedObject(); }

 private:
  class GiftListView final : public ListView<Item*> {
   public:
    explicit GiftListView(const std::vector<Item*>& items);
    virtual ~GiftListView() override = default;

    virtual void confirm() override {}  // ListView<Item*>, see GiftWindow::confirm()
    virtual void selectUp() override;  // ListView<Item*>
    virtual void selectDown() override;  // ListView<Item*>

   private:
    void updateDesc();

    ax::Label* _descLabel;
  };

  void confirm();

  Player* _player;
  Npc* _npc;
  ax::ui::ImageView* _background;
  std::unique_ptr<GiftListView> _giftListView;
  bool _isGiven{};
  bool _wereControlHintsVisible{};
};

}  // namespace requiem

#endif  // REQUIEM_UI_GIFT_GIFT_WINDOW_H_
