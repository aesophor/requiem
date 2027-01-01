// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_ITEM_FURNITURE_H_
#define REQUIEM_ITEM_FURNITURE_H_

#include <filesystem>
#include <string>
#include <vector>

#include "Item.h"

namespace requiem {

// Something that the player can place in their house.
class Furniture final : public Item {
 public:
  enum class Placement {
    FLOOR,
    WALL
  };

  struct Profile final {
    explicit Profile(const std::filesystem::path& jsonFilePath);

    Furniture::Placement placement;
    bool isFixed;  // belongs to the house: can be moved around in it, but never taken away
    bool isKeepsake;  // a memory of somebody: can be stored, but never sold, discarded or given away
    std::vector<std::string> interactCmds;  // executed when the player interacts with it
    std::string interactHint;
  };

  explicit Furniture(const std::filesystem::path& jsonFilePath);
  virtual ~Furniture() override = default;

  virtual void import(const std::filesystem::path& jsonFilePath) override;  // Importable
  virtual bool isDisposable() const override { return !isFixed() && !_furnitureProfile.isKeepsake; }  // Item
  virtual bool isStorable() const override { return !isFixed(); }  // Item

  inline const Furniture::Profile& getFurnitureProfile() const { return _furnitureProfile; }
  inline bool isFixed() const { return _furnitureProfile.isFixed; }
  inline bool isOnWall() const { return _furnitureProfile.placement == Placement::WALL; }

  // What it looks like when placed. Its bottom row of pixels touches the floor.
  std::filesystem::path getSpritePath() const;

 private:
  Furniture::Profile _furnitureProfile;
};

}  // namespace requiem

#endif  // REQUIEM_ITEM_FURNITURE_H_
