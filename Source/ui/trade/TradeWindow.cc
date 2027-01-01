// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "TradeWindow.h"

#include <algorithm>

#include "Assets.h"
#include "character/Player.h"
#include "input/InputManager.h"
#include "scene/SceneManager.h"
#include "util/AxUtil.h"
#include "util/StringUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr float kMarginLeft = 10.0f;
constexpr float kMarginRight = 10.0f;
constexpr float kMarginTop = 25.0f;
constexpr float kMarginBottom = 26.0f;

}  // namespace

TradeWindow::TradeWindow(Character* buyer, Character* seller)
    : TradeWindow{buyer, seller, seller->getAllies().contains(buyer) ? Mode::ALLY : Mode::TRADE} {}

TradeWindow::TradeWindow(Character* buyer, Character* seller, const Mode mode)
    : Window{},
      _contentBackground{ui::ImageView::create(string{kTradeBg})},
      _tabView{std::make_unique<TabView>()},
      _tradeListView{std::make_unique<TradeListView>(this)},
      _mode{mode},
      _buyer{buyer},
      _seller{seller} {
  // Resize window: Make the window slightly larger than `_contentBackground`.
  auto tradeWindowSize = _contentBackground->getContentSize();
  tradeWindowSize.width += kMarginLeft + kMarginRight;
  tradeWindowSize.height += kMarginTop + kMarginBottom;
  resize(tradeWindowSize);

  _contentBackground->setAnchorPoint({0, 1});
  ax_util::setAliasTexParameters(_contentBackground);

  _contentLayout->setLayoutType(ui::Layout::Type::ABSOLUTE);
  _contentLayout->setAnchorPoint({0, 1});
  _contentLayout->addChild(_contentBackground, 0);

  // Place two tabs: the first one shows Npc's inventory/goods,
  // the second one shows player's inventory.
  _tabView->getLayout()->setAnchorPoint({0, 1});
  _tabView->addTab("EQUIP");
  _tabView->addTab("USE");
  _tabView->addTab("MISC");
  _tabView->addTab("HOME");
  _tabView->selectTab(0);
  selectNonEmptyTab();
  _contentLayout->addChild(_tabView->getLayout());

  // Place trade list view.
  _tradeListView->getLayout()->setPosition({5, -5});
  _contentLayout->addChild(_tradeListView->getLayout());

  update(0);
}

void TradeWindow::update(float) {
  const bool isPlayerReceiving = dynamic_cast<Player*>(_buyer);
  Character* other = isPlayerReceiving ? _seller : _buyer;
  const char* action = "";
  switch (_mode) {
    case Mode::TRADE:
      action = isPlayerReceiving ? "Buying from" : "Selling to";
      break;
    case Mode::ALLY:
      action = isPlayerReceiving ? "Receiving from" : "Giving to";
      break;
    case Mode::STORAGE:
      action = isPlayerReceiving ? "Taking from" : "Putting into";
      break;
  }
  string title = string_util::format("%s: %s", action, other->getCharacterProfile().name.c_str());
  if (_mode == Mode::TRADE) {
    Character* player = isPlayerReceiving ? _buyer : _seller;
    if (!isPlayerReceiving) {
      title += string_util::format(" (%d gold)", other->getGoldBalance());  // the others can run out of it
    }
    title += string_util::format(" | Your gold: %d", player->getGoldBalance());
  }
  setTitle(title);

  Item::Type selectedItemType = static_cast<Item::Type>(_tabView->getSelectedTab()->getIndex());
  _tradeListView->showCharactersItemByType(_seller, selectedItemType);
  updateControlHints();
}

bool TradeWindow::isTradable(const Item* item) const {
  return isFree() || (!item->isGold() && item->isDisposable() && item->getItemProfile().price > 0);
}

void TradeWindow::updateControlHints() const {
  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  const auto current = controlHints->getCurrentProfile();
  // Something else may be open on top of this window.
  if (!isVisible() || (current != ControlHints::Profile::TRADE && current != ControlHints::Profile::TRADE_EMPTY)) {
    return;
  }

  const auto profile = _tradeListView->getObjects().empty() ? ControlHints::Profile::TRADE_EMPTY
                                                            : ControlHints::Profile::TRADE;
  if (profile != current) {
    controlHints->switchToProfile(profile);
  }
}

void TradeWindow::handleInput() {
  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_Q) ||
      IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_E)) {
    toggleBuySell();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_LEFT_ARROW)) {
    _tabView->selectPrev();
    _tradeListView->clearRefusal();
    update(0);
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_RIGHT_ARROW)) {
    _tabView->selectNext();
    _tradeListView->clearRefusal();
    update(0);
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_UP_ARROW)) {
    _tradeListView->selectUp();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_DOWN_ARROW)) {
    _tradeListView->selectDown();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER)) {
    _tradeListView->confirm();
  }
}

void TradeWindow::setVisible(bool visible) {
  if (!isVisible() && visible) {
    auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
    controlHints->pushProfile(ControlHints::Profile::TRADE);
    // The dialogue that opened this window is still fading out, and it has hidden the hints.
    controlHints->setVisible(true);
  } else if (isVisible() && !visible) {
    auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
    controlHints->popProfile();
  }

  Window::setVisible(visible);
}

void TradeWindow::toggleBuySell() {
  std::swap(_buyer, _seller);
  selectNonEmptyTab();
  _tradeListView->clearRefusal();
  update(0);
}

void TradeWindow::selectNonEmptyTab() {
  auto isEmpty = [this](const int tabIndex) {
    const auto& items = _seller->getInventory()[static_cast<Item::Type>(tabIndex)];
    return std::none_of(items.begin(), items.end(), [this](const Item* item) { return isTradable(item); });
  };

  if (!isEmpty(_tabView->getSelectedTab()->getIndex())) {
    return;
  }
  for (int i = 0; i < _tabView->getTabCount(); i++) {
    if (!isEmpty(i)) {
      _tabView->selectTab(i);
      return;
    }
  }
}

}  // namespace requiem
