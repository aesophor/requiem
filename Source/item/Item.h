// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_ITEM_ITEM_H_
#define REQUIEM_ITEM_ITEM_H_

#include <memory>
#include <string>

#include <axmol.h>
#include <box2d/box2d.h>

#include "DynamicActor.h"
#include "Importable.h"

namespace requiem {

class Item : public DynamicActor, public Importable {
 public:
  enum Type {
    EQUIPMENT,
    CONSUMABLE,
    MISC,
    FURNITURE,
    SIZE
  };

  struct Profile final {
    explicit Profile(const std::filesystem::path& jsonFilePath);

    std::filesystem::path jsonFilePath;
    std::filesystem::path textureResDirPath;
    Item::Type itemType;
    std::string name;
    std::string desc;
    int price;
    bool isKeepsake;  // a memory of somebody: can be stored, but never sold, discarded or given away
  };

  // Create an item by automatically deducing its concrete type
  // based on the json passed in.
  static std::unique_ptr<Item> create(const std::filesystem::path& jsonFilePath);

  virtual ~Item() override = default;

  virtual bool showOnMap(float x, float y) override;  // DynamicActor
  virtual void update(const float delta) override;  // DynamicActor
  virtual void import(const std::filesystem::path& jsonFilePath) override;  // Importable

  inline Item::Profile& getItemProfile() { return _itemProfile; }
  inline const Item::Profile& getItemProfile() const { return _itemProfile; }
  inline const std::string& getName() const { return _itemProfile.name; }
  inline const std::string& getDesc() const { return _itemProfile.desc; }
  std::filesystem::path getIconPath() const;
  bool isGold() const;

  // Whether the owner can part with this item by discarding it, selling it or giving it away.
  virtual bool isDisposable() const { return !_itemProfile.isKeepsake; }
  // Whether this item can be put into the chest at home.
  virtual bool isStorable() const { return !isGold(); }

  inline int getAmount() const { return _amount; }
  inline void setAmount(int amount) { _amount = amount; }

 protected:
  explicit Item(const std::filesystem::path& jsonFilePath);

  void defineBody(b2BodyType bodyType,
                  float x,
                  float y,
                  short categoryBits,
                  short maskBits);

  void handleVerticalFloatingMovement(const float delta);

  Item::Profile _itemProfile;
  int _amount{1};
  float _accumulatedDelta{};  // used for in-game-map up & down floating.
};

}  // namespace requiem

#endif  // REQUIEM_ITEM_ITEM_H_
