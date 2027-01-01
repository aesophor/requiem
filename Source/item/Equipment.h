// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_ITEM_EQUIPMENT_H_
#define REQUIEM_ITEM_EQUIPMENT_H_

#include <array>
#include <string>

#include "Item.h"
#include "gameplay/StatBonus.h"

namespace requiem {

class Equipment : public Item {
 public:
  enum Type {
    WEAPON,
    HEADGEAR,
    ARMOR,
    GAUNTLETS,
    BOOTS,
    CAPE,
    RING,
    SIZE
  };

  enum Sfx {
    SFX_SWING,
    SFX_HIT,
    SFX_SIZE
  };

  static inline const std::array<std::string, Equipment::Type::SIZE> kEquipmentTypeStr{{
    "WEAPON",
    "HEADGEAR",
    "ARMOR",
    "GAUNTLETS",
    "BOOTS",
    "CAPE",
    "RING"
  }};

  struct Profile final {
    explicit Profile(const std::filesystem::path& jsonFilePath);

    Equipment::Type equipmentType;
    int bonusPhysicalDamage;
    int bonusMagicalDamage;
    int bonusStr;
    int bonusDex;
    int bonusInt;
    int bonusLuk;
    int bonusMoveSpeed;
    int bonusJumpHeight;
    std::array<std::filesystem::path, Equipment::Sfx::SFX_SIZE> sfxFilePaths;
  };

  explicit Equipment(const std::filesystem::path& jsonFilePath);
  virtual ~Equipment() override = default;

  virtual void import(const std::filesystem::path& jsonFilePath) override;  // Importable

  inline Equipment::Profile& getEquipmentProfile() { return _equipmentProfile; }
  inline const Equipment::Profile& getEquipmentProfile() const {
    return _equipmentProfile;
  }

  // A weapon's physical damage is added to its owner's, that of anything else protects its owner.
  inline bool isWeapon() const { return _equipmentProfile.equipmentType == Type::WEAPON; }
  inline int getDefense() const { return isWeapon() ? 0 : _equipmentProfile.bonusPhysicalDamage; }
  StatBonus getStatBonus() const;

  const std::filesystem::path& getSfxFilePath(const Equipment::Sfx sfx) const {
    return _equipmentProfile.sfxFilePaths[sfx];
  }

 private:
  static inline const std::array<std::string, Equipment::Sfx::SFX_SIZE> _kEquipmentSfxStr{{
    "swing",
    "hit",
  }};

  Equipment::Profile _equipmentProfile;
};

}  // namespace requiem

#endif  // REQUIEM_ITEM_EQUIPMENT_H_
