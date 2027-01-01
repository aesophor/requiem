// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_GAMEPLAY_STAT_BONUS_H_
#define REQUIEM_GAMEPLAY_STAT_BONUS_H_

#include <cctype>
#include <string>
#include <utility>

namespace requiem {

// What a meal or a piece of equipment adds to a character's stats.
struct StatBonus final {
  int strength{};
  int dexterity{};
  int intelligence{};
  int luck{};
  int physicalDamage{};
  int magicalDamage{};
  int moveSpeed{};
  int jumpHeight{};

  bool operator==(const StatBonus&) const = default;
  inline bool isEmpty() const { return *this == StatBonus{}; }

  StatBonus& operator+=(const StatBonus& other) {
    strength += other.strength;
    dexterity += other.dexterity;
    intelligence += other.intelligence;
    luck += other.luck;
    physicalDamage += other.physicalDamage;
    magicalDamage += other.magicalDamage;
    moveSpeed += other.moveSpeed;
    jumpHeight += other.jumpHeight;
    return *this;
  }

  // e.g. "Strength +4, damage +10"
  std::string toString() const {
    const std::pair<const char*, int> entries[] = {
      {"strength", strength},
      {"dexterity", dexterity},
      {"intelligence", intelligence},
      {"luck", luck},
      {"damage", physicalDamage},
      {"magic damage", magicalDamage},
      {"move speed", moveSpeed},
      {"jump height", jumpHeight},
    };

    std::string ret;
    for (const auto& [name, value] : entries) {
      if (value != 0) {
        ret += (ret.empty() ? "" : ", ") + std::string{name} + (value > 0 ? " +" : " ") + std::to_string(value);
      }
    }
    if (!ret.empty()) {
      ret[0] = static_cast<char>(std::toupper(ret[0]));
    }
    return ret;
  }
};

}  // namespace requiem

#endif  // REQUIEM_GAMEPLAY_STAT_BONUS_H_
