// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_ITEM_KEY_H_
#define REQUIEM_ITEM_KEY_H_

#include <string>

#include "MiscItem.h"

namespace requiem {

class Key : public MiscItem {
 public:
  struct Profile final {
    explicit Profile(const std::filesystem::path& jsonFilePath);

    std::filesystem::path targetTmxFilePath;
    int targetPortalId;
  };

  explicit Key(const std::filesystem::path& jsonFilePath);
  virtual ~Key() override = default;

  // Without its key, the player may never be able to open a door again.
  virtual bool isDisposable() const override { return false; }  // Item
  virtual bool isStorable() const override { return false; }  // Item

  inline const Key::Profile& getKeyProfile() const { return _keyProfile; }

 private:
  Key::Profile _keyProfile;
};

}  // namespace requiem

#endif  // REQUIEM_ITEM_KEY_H_
