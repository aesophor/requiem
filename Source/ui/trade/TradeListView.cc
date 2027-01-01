// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "TradeListView.h"

#include <algorithm>
#include <memory>

#include "Assets.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/AmountSelectionWindow.h"
#include "ui/Colorscheme.h"
#include "ui/WindowManager.h"
#include "ui/hud/Notifications.h"
#include "ui/trade/TradeWindow.h"
#include "util/AxUtil.h"
#include "util/StringUtil.h"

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

constexpr float kPriceRightX = 280.0f;
constexpr float kPriceY = -2.0f;

}  // namespace

TradeListView::TradeListView(TradeWindow* tradeWindow)
    : ListView<Item*>{kVisibleItemCount, kWidth, kHeight, kItemGapHeight, kItemRegular, kItemHighlighted},
      _tradeWindow{tradeWindow},
      _descLabel{Label::createWithTTF("", string{assets::kRegularFont}, assets::kRegularFontSize)} {
  for (const auto& listViewItem : _listViewItems) {
    Label* priceLabel = Label::createWithTTF("", string{kRegularFont}, kRegularFontSize);
    priceLabel->getFontAtlas()->setAliasTexParameters();
    priceLabel->setTextColor(colorscheme::kGrey);
    listViewItem->getLayout()->addChild(priceLabel);
    priceLabel->setAnchorPoint({1, 1});
    priceLabel->setPosition({kPriceRightX, kPriceY});
    _priceLabels[listViewItem.get()] = priceLabel;
  }

  // _setObjectCallback is called at the end of ListView<T>::ListViewItem::setObject()
  // see ui/ListView.h
  _setObjectCallback = [this](ListViewItem* listViewItem, Item* item) {
    ui::ImageView* icon = listViewItem->getIcon();
    Label* label = listViewItem->getLabel();

    assert(item != nullptr);
    icon->loadTexture(item->getIconPath().native());
    ax_util::setAliasTexParameters(icon);
    label->setString(Notifications::toItemText(item->getName(), item->getAmount()));
    _priceLabels.at(listViewItem)->setString(
        _tradeWindow->isFree() ? "" : string_util::format("%d gold", item->getItemProfile().price));
  };

  _descLabel->getFontAtlas()->setAliasTexParameters();
  _descLabel->setAnchorPoint({0, 1});
  _descLabel->setPosition({kDescLabelX, kDescLabelY});
  _descLabel->setWidth(kWidth - kDescLabelX * 2);
  _descLabel->enableWrap(true);
  _layout->addChild(_descLabel);
}


void TradeListView::confirm() {
  Item* item = getSelectedObject();
  if (!item) {
    return;
  }

  Character* seller = _tradeWindow->getSeller();
  Character* buyer = _tradeWindow->getBuyer();

  // What can't be sold isn't listed, see TradeWindow::isTradable().
  const bool isStoring = _tradeWindow->getMode() == TradeWindow::Mode::STORAGE;
  if (isStoring ? !item->isStorable() : !item->isDisposable()) {
    refuse(isStoring ? "You can't store this." : "You can't give this away.");
    return;
  }

  int maxAmount = item->getAmount();
  if (!_tradeWindow->isFree()) {  // what's for sale always has a price
    maxAmount = std::min(maxAmount, buyer->getGoldBalance() / item->getItemProfile().price);
  }

  if (maxAmount == 0) {
    refuseForLackOfGold(buyer);

  } else if (item->getAmount() == 1) {
    doTrade(buyer, seller, item, 1);

  } else {
    auto window = std::make_unique<AmountSelectionWindow>(maxAmount);
    AmountSelectionWindow* windowRawPtr = window.get();

    auto onSubmit = [windowRawPtr, this, buyer, seller, item, maxAmount]() {
      // The text consists of a few digits only.
      const int amount = std::stoi(windowRawPtr->getTextField()->getString());
      if (amount < 1 || amount > maxAmount) {
        refuse(string_util::format("Choose a number from 1 to %d.", maxAmount));
        return;
      }
      if (std::find(_objects.begin(), _objects.end(), item) != _objects.end()) {
        doTrade(buyer, seller, item, amount);
      }
    };

    auto onDismiss = []() {
      // Close AmountSelectionWindow which
      // should be at the top at this moment.
      auto wm = SceneManager::the().getCurrentScene<GameScene>()->getWindowManager();
      wm->pop();
    };

    window->getTextField()->setOnSubmit(onSubmit);
    window->getTextField()->setOnDismiss(onDismiss);
    window->getTextField()->setOnCancel(onDismiss);
    window->getTextField()->setReceivingInput(true);

    auto wm = SceneManager::the().getCurrentScene<GameScene>()->getWindowManager();
    wm->push(std::move(window));
  }
}

void TradeListView::selectUp() {
  ListView<Item*>::selectUp();
  clearRefusal();
}

void TradeListView::selectDown() {
  ListView<Item*>::selectDown();
  clearRefusal();
}

void TradeListView::refuse(const string& reason) {
  _refusal = reason;
  updateDesc();
}

void TradeListView::clearRefusal() {
  refuse("");
}

void TradeListView::updateDesc() {
  const Item* item = getSelectedObject();
  _descLabel->setString(!_refusal.empty() ? _refusal : item ? item->getDesc() : "Nothing here yet.");
  _descLabel->setTextColor(!_refusal.empty() ? colorscheme::kLightRed :
                           item ? colorscheme::kWhite : colorscheme::kGrey);
}

void TradeListView::showCharactersItemByType(Character* owner, Item::Type itemType) {
  // Show the owner's items of the specified type.
  vector<Item*> items;
  for (Item* item : owner->getInventory()[itemType]) {
    if (_tradeWindow->isTradable(item)) {
      items.push_back(item);
    }
  }
  setObjects(items);
  updateDesc();
}

void TradeListView::refuseForLackOfGold(Character* buyer) {
  refuse(dynamic_cast<Player*>(buyer) ? "You don't have enough gold."
                                      : buyer->getCharacterProfile().name + " doesn't have enough gold.");
}

void TradeListView::doTrade(Character* buyer,
                            Character* seller,
                            Item* item,
                            const int amount) {
  clearRefusal();

  if (_tradeWindow->isFree()) {
    transferForFree(buyer, seller, item, amount);
    return;
  }

  auto buyingPlayer = dynamic_cast<Player*>(buyer);
  const int totalPrice = item->getItemProfile().price * amount;
  if (buyer->getGoldBalance() < totalPrice) {
    refuseForLackOfGold(buyer);
    return;
  }

  // Player would announce each of these, but it's one trade. The item may be destroyed below.
  const string itemJsonFilePath = item->getItemProfile().jsonFilePath;
  const string itemText = Notifications::toItemText(item->getName(), amount);
  const shared_ptr<Item> gold = Item::create(kGoldCoin);
  buyer->Character::removeItem(gold.get(), totalPrice);
  seller->Character::addItem(Item::create(kGoldCoin), totalPrice);
  buyer->Character::addItem(Item::create(itemJsonFilePath), amount);
  seller->Character::removeItem(item, amount);

  auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
  notifications->show(string_util::format("%s %s for %d gold.", buyingPlayer ? "Bought" : "Sold",
                                          itemText.c_str(), totalPrice));

  // Both the item and the gold may be what a quest asks for.
  if (auto player = buyingPlayer ? buyingPlayer : dynamic_cast<Player*>(seller)) {
    player->getQuestBook().update(Quest::Objective::Type::COLLECT);
  }
}

void TradeListView::transferForFree(Character* buyer,
                                    Character* seller,
                                    Item* item,
                                    const int amount) const {
  const bool isStorage = _tradeWindow->getMode() == TradeWindow::Mode::STORAGE;
  const string itemJsonFilePath = item->getItemProfile().jsonFilePath;
  const string itemText = Notifications::toItemText(item->getName(), amount);
  auto receivingPlayer = dynamic_cast<Player*>(buyer);

  // The item is only moved, so Player shouldn't announce that it has been acquired or removed.
  buyer->Character::addItem(Item::create(itemJsonFilePath), amount);
  seller->Character::removeItem(item, amount);

  const string message = receivingPlayer ? "Took " + itemText + "." :
                         isStorage ? "Stored " + itemText + "." :
                                     "Gave " + itemText + " to " + buyer->getCharacterProfile().name + ".";
  auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
  notifications->show(message);

  if (receivingPlayer) {
    receivingPlayer->getQuestBook().update(Quest::Objective::Type::COLLECT);
  }
}

}  // namespace requiem
