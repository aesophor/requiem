// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "HomeStorage.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "util/Logger.h"

namespace fs = std::filesystem;
using namespace std;

namespace requiem {

namespace {

constexpr char kHomeStorageJson[] = "Data/character/home_storage.json";

}  // namespace

HomeStorage::HomeStorage() : Character{kHomeStorageJson} {}

bool HomeStorage::isEmpty() const {
  return std::all_of(_inventory.begin(), _inventory.end(), [](const auto& items) { return items.empty(); });
}

HomeStorage::ItemAmounts HomeStorage::getItemAmounts() const {
  ItemAmounts itemAmounts;
  for (const auto& items : _inventory) {
    for (const auto item : items) {
      itemAmounts.emplace_back(item->getItemProfile().jsonFilePath, item->getAmount());
    }
  }
  return itemAmounts;
}

void HomeStorage::setItemAmounts(const ItemAmounts& itemAmounts) {
  for (auto& items : _inventory) {
    items.clear();
  }
  _items.clear();

  for (const auto& [itemJsonFilePath, amount] : itemAmounts) {
    error_code ec;
    if (amount <= 0 || !fs::exists(itemJsonFilePath, ec)) {
      VGLOG(LOG_ERR, "Failed to put [%s] (%d) into the home storage.", itemJsonFilePath.c_str(), amount);
      continue;
    }
    addItem(Item::create(itemJsonFilePath), amount);
  }
}

}  // namespace requiem
