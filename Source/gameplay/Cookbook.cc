// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Cookbook.h"

#include <algorithm>

#include "Assets.h"
#include "character/Player.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/JsonUtil.h"
#include "util/Logger.h"
#include "util/StringUtil.h"

using namespace std;
using namespace requiem::assets;

namespace requiem {

namespace {

shared_ptr<Item> createItem(const string& jsonFilePath) {
  std::error_code ec;
  if (!fs::exists(jsonFilePath, ec)) {
    VGLOG(LOG_ERR, "No such item: [%s].", jsonFilePath.c_str());
    return nullptr;
  }
  return Item::create(jsonFilePath);
}

}  // namespace

Cookbook::Cookbook() {
  rapidjson::Document json = json_util::loadFromFile(kRecipesJson);
  if (json.HasParseError() || !json.IsObject() || !json.HasMember("recipes") || !json["recipes"].IsArray()) {
    VGLOG(LOG_ERR, "Failed to load recipes from [%s].", kRecipesJson.c_str());
    return;
  }

  for (const auto& recipeJson : json["recipes"].GetArray()) {
    Recipe recipe;
    recipe.id = recipeJson["id"].GetString();
    recipe.result = createItem(recipeJson["result"].GetString());
    recipe.amount = recipeJson["amount"].GetInt();
    recipe.unlockFlag = recipeJson["unlockFlag"].GetString();

    bool isValid = recipe.result != nullptr;
    for (const auto& keyValue : recipeJson["ingredients"].GetObject()) {
      shared_ptr<Item> ingredient = createItem(keyValue.name.GetString());
      isValid = isValid && ingredient;
      recipe.ingredients.emplace_back(std::move(ingredient), keyValue.value.GetInt());
    }
    if (isValid) {
      _recipes.push_back(std::move(recipe));
    }
  }
}

vector<const Cookbook::Recipe*> Cookbook::getKnownRecipes() const {
  vector<const Recipe*> ret;
  for (const auto& recipe : _recipes) {
    if (isKnown(recipe)) {
      ret.push_back(&recipe);
    }
  }
  return ret;
}

bool Cookbook::isKnown(const Recipe& recipe) {
  return recipe.unlockFlag.empty() ||
    SceneManager::the().getCurrentScene<GameScene>()->getStoryFlags()->get(recipe.unlockFlag) >= 1;
}

bool Cookbook::hasIngredients(const Recipe& recipe, const Player& player) {
  return std::all_of(recipe.ingredients.begin(), recipe.ingredients.end(), [&player](const auto& ingredient) {
    return player.getItemAmount(ingredient.first->getItemProfile().jsonFilePath) >= ingredient.second;
  });
}

bool Cookbook::cook(const Recipe& recipe, Player& player) {
  if (!hasIngredients(recipe, player)) {
    return false;
  }

  // One notification for the whole dish is enough, so skip those of Player's.
  for (const auto& [ingredient, amount] : recipe.ingredients) {
    player.Character::removeItem(ingredient.get(), amount);
  }
  player.Character::addItem(Item::create(recipe.result->getItemProfile().jsonFilePath), recipe.amount);
  player.getQuestBook().update(Quest::Objective::Type::COLLECT);

  auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
  // "You cooked Beef (cooked)." would sound odd.
  const string& name = recipe.result->getName();
  notifications->show(string_util::format("You cooked %s.", name.substr(0, name.find(" (cooked)")).c_str()));
  return true;
}

}  // namespace requiem
