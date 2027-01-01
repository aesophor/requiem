// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_TRADE_TRADE_WINDOW_H_
#define REQUIEM_UI_TRADE_TRADE_WINDOW_H_

#include <memory>

#include <axmol.h>
#include <ui/UIImageView.h>
#include <ui/UILayout.h>
#include "ui/Window.h"
#include "character/Character.h"
#include "ui/TabView.h"
#include "ui/trade/TradeListView.h"

namespace requiem {

class TradeWindow : public Window {
 public:
  enum class Mode {
    TRADE,  // items are paid for with gold
    ALLY,  // items are given away for free
    STORAGE  // items are moved to/from the chest at home for free
  };

  // `mode` is TRADE or ALLY, depending on whether the two are allies.
  TradeWindow(Character* buyer, Character* seller);
  TradeWindow(Character* buyer, Character* seller, const Mode mode);
  virtual ~TradeWindow() = default;

  virtual void update(const float delta) override;  // Window
  virtual void handleInput() override;  // Window
  virtual void setVisible(bool visible) override;  // Window

  void toggleBuySell();

  inline Mode getMode() const { return _mode; }
  inline bool isFree() const { return _mode != Mode::TRADE; }
  // Gold, keepsakes and things without a price can be moved for free, but they can't be bought or sold.
  bool isTradable(const Item* item) const;
  inline Character* getBuyer() const { return _buyer; }
  inline Character* getSeller() const { return _seller; }

 private:
  void updateControlHints() const;
  // Stay on the selected tab if the seller has such items, or else select the first tab with any.
  void selectNonEmptyTab();

  ax::ui::ImageView* _contentBackground;
  std::unique_ptr<TabView> _tabView;
  std::unique_ptr<TradeListView> _tradeListView;

  const Mode _mode;
  Character* _buyer;
  Character* _seller;
};

}  // namespace requiem

#endif  // REQUIEM_UI_TRADE_TRADE_WINDOW_H_
