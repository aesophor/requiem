// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_GAMEPLAY_COOKBOOK_H_
#define REQUIEM_GAMEPLAY_COOKBOOK_H_

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "item/Item.h"

namespace requiem {

class Player;

// All the recipes in the game, see Data/gameplay/recipes.json.
class Cookbook final {
 public:
  struct Recipe final {
    std::string id;
    std::shared_ptr<Item> result;
    int amount{1};
    std::vector<std::pair<std::shared_ptr<Item>, int>> ingredients;  // <item, amount>
    std::string unlockFlag;  // the story flag set by whoever teaches it, empty if known from the start
  };

  Cookbook();

  std::vector<const Recipe*> getKnownRecipes() const;
  static bool isKnown(const Recipe& recipe);
  static bool hasIngredients(const Recipe& recipe, const Player& player);
  // @return false if the player lacks any of the ingredients.
  static bool cook(const Recipe& recipe, Player& player);

  inline const std::vector<Recipe>& getRecipes() const { return _recipes; }

 private:
  std::vector<Recipe> _recipes;
};

}  // namespace requiem

#endif  // REQUIEM_GAMEPLAY_COOKBOOK_H_
