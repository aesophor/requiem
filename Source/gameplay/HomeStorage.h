// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_GAMEPLAY_HOME_STORAGE_H_
#define REQUIEM_GAMEPLAY_HOME_STORAGE_H_

#include <string>
#include <utility>
#include <vector>

#include "character/Character.h"

namespace requiem {

// The items in the chest at home. TradeWindow moves items between two characters,
// so this is a character too, but one that is never shown on any map.
class HomeStorage final : public Character {
 public:
  using ItemAmounts = std::vector<std::pair<std::string, int>>;  // {itemJsonFilePath, amount}

  HomeStorage();
  virtual ~HomeStorage() override = default;

  bool isEmpty() const;
  ItemAmounts getItemAmounts() const;
  void setItemAmounts(const ItemAmounts& itemAmounts);
};

}  // namespace requiem

#endif  // REQUIEM_GAMEPLAY_HOME_STORAGE_H_
