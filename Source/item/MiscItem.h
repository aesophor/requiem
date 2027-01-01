// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_ITEM_MISC_ITEM_H_
#define REQUIEM_ITEM_MISC_ITEM_H_

#include <string>
#include <vector>

#include "Item.h"

namespace requiem {

class MiscItem : public Item {
 public:
  explicit MiscItem(const std::filesystem::path& jsonFilePath);

  // The player needs this item again and again, so it can't be given away.
  virtual bool isDisposable() const override { return !isUsable() && Item::isDisposable(); }  // Item
  virtual bool isStorable() const override { return !isUsable() && Item::isStorable(); }  // Item

  // Using this item runs these console commands. It isn't used up.
  inline bool isUsable() const { return !_useCmds.empty(); }
  inline const std::vector<std::string>& getUseCmds() const { return _useCmds; }

 private:
  std::vector<std::string> _useCmds;
};

}  // namespace requiem

#endif  // REQUIEM_ITEM_MISC_ITEM_H_
