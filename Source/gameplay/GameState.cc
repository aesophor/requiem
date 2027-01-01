// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "GameState.h"

#include <algorithm>
#include <initializer_list>
#include <system_error>
#include <vector>

#include "character/Npc.h"
#include "quest/KillTargetObjective.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/JsonUtil.h"

using namespace std;

namespace requiem {

namespace {

// Whether json_util::extractJsonObject<T>() is able to read `val`: it asserts that the types match.
template <typename T>
bool canExtract(const rapidjson::Value& val) {
  if constexpr (std::is_same_v<T, bool>) {
    return val.IsBool();
  } else if constexpr (std::is_same_v<T, uint64_t>) {
    return val.IsUint64();
  } else if constexpr (std::is_same_v<T, int>) {
    return val.IsInt();
  } else if constexpr (std::is_same_v<T, float>) {
    return val.IsNumber();
  } else if constexpr (std::is_same_v<T, string>) {
    return val.IsString();
  } else if constexpr (std::is_same_v<T, rapidjson::Value>) {
    return val.IsObject();
  } else if constexpr (json_util::is_pair<T>) {
    return val.IsArray() && val.Size() == 2 &&
           canExtract<typename T::first_type>(val[0]) && canExtract<typename T::second_type>(val[1]);
  } else if constexpr (json_util::is_map<T>) {
    return val.IsObject() && std::all_of(val.MemberBegin(), val.MemberEnd(), [](const auto& kv) {
      return canExtract<typename T::key_type>(kv.name) && canExtract<typename T::mapped_type>(kv.value);
    });
  } else if constexpr (json_util::is_vector<T>) {
    return val.IsArray() && std::all_of(val.Begin(), val.End(), canExtract<typename T::value_type>);
  } else {
    static_assert(json_util::dependent_false_v<T>, "unsupported type");
  }
}

// Whether `obj` has all of these keys, and their values are of type T.
template <typename T>
bool hasAll(const rapidjson::Value& obj, initializer_list<const char*> keys) {
  if (!obj.IsObject()) {
    return false;
  }
  for (const auto key : keys) {
    const auto it = obj.FindMember(key);
    if (it == obj.MemberEnd() || !canExtract<T>(it->value)) {
      VGLOG(LOG_ERR, "Missing or bad value in game save, key: [%s].", key);
      return false;
    }
  }
  return true;
}

bool isUsableMapFile(const fs::path& tmxMapFilePath) {
  error_code ec;
  return tmxMapFilePath.extension() == ".tmx" && fs::is_regular_file(tmxMapFilePath, ec);
}

bool isUsableInventory(const rapidjson::Value& obj) {
  return hasAll<map<string, int>>(obj, {"items"}) &&
         hasAll<vector<vector<string>>>(obj, {"inventory"}) &&
         hasAll<vector<string>>(obj, {"equipmentSlots"});
}

bool isUsableGameMapState(const rapidjson::Value& obj) {
  if (!hasAll<string>(obj, {"tmxTiledMapFilePath"}) ||
      !hasAll<vector<string>>(obj, {"npcSpawningBlacklist", "activatedTriggers"}) ||
      !hasAll<map<string, bool>>(obj, {"allPortalStates"}) ||
      !hasAll<pair<float, float>>(obj, {"playerPos"})) {
    return false;
  }

  const char* tmxMapFilePath = obj["tmxTiledMapFilePath"].GetString();
  if (!isUsableMapFile(tmxMapFilePath)) {
    VGLOG(LOG_ERR, "No such map: [%s].", tmxMapFilePath);
    return false;
  }
  return true;
}

bool isUsablePlayerState(const rapidjson::Value& obj) {
  if (!hasAll<string>(obj, {"name"}) ||
      !hasAll<int>(obj, {"level", "exp", "fullHealth", "fullStamina", "fullMagicka", "health", "stamina", "magicka",
                         "strength", "dexterity", "intelligence", "luck", "baseMeleeDamage"}) ||
      !hasAll<float>(obj, {"moveSpeed", "jumpHeight", "attackForce", "attackTime", "attackRange"}) ||
      !hasAll<bool>(obj, {"canDoubleJump"}) ||
      !hasAll<rapidjson::Value>(obj, {"inventory", "skills", "questBook", "party"})) {
    return false;
  }

  const auto& party = obj["party"];
  return isUsableInventory(obj["inventory"]) &&
         hasAll<vector<string>>(obj["skills"], {"skills"}) &&
         hasAll<vector<pair<string, int>>>(obj["questBook"], {"inProgress", "completed"}) &&
         hasAll<vector<string>>(party, {"members"}) &&
         hasAll<vector<rapidjson::Value>>(party, {"waitingMembersLocationInfo"}) &&
         std::all_of(party["waitingMembersLocationInfo"].Begin(), party["waitingMembersLocationInfo"].End(),
                     [](const rapidjson::Value& locInfo) {
                       return hasAll<string>(locInfo, {"npcJsonFilePath", "tmxMapFilePath"}) &&
                              hasAll<float>(locInfo, {"x", "y"});
                     });
}

// Checks everything that load() can't do without, so that it never stops halfway.
// What only newer saves have isn't checked here, load() skips those parts that are unusable.
bool isUsableSave(const rapidjson::Document& json) {
  return !json.HasParseError() &&
         hasAll<rapidjson::Value>(json, {"player", "gameMap", "inGameTime", "roomRentalTracker",
                                         "latestNpcDialogueTrees", "hotkeys"}) &&
         isUsablePlayerState(json["player"]) &&
         isUsableGameMapState(json["gameMap"]) &&
         hasAll<int>(json["inGameTime"], {"hour", "minute", "second"}) &&
         hasAll<uint64_t>(json["inGameTime"], {"secondsElapsed"}) &&
         hasAll<vector<InGameTime::DeferredCmd>>(json["inGameTime"], {"deferredCmdsMinHeap"}) &&
         hasAll<vector<string>>(json["roomRentalTracker"], {"checkedInInns"}) &&
         hasAll<map<string, string>>(json["latestNpcDialogueTrees"], {"latestNpcDialogueTrees"}) &&
         hasAll<vector<string>>(json["hotkeys"], {"hotkeys"});
}

bool isNpcFile(const fs::path& jsonFilePath) {
  const rapidjson::Document json = json_util::loadFromFile(jsonFilePath);
  return json.IsObject() && json.HasMember("disposition") && json.HasMember("dialogueTree");
}

}  // namespace

bool GameState::save() {
  _json.SetObject();

  _json.AddMember("gameMap", serializeGameMapState(), _allocator);
  _json.AddMember("player", serializePlayerState(), _allocator);
  _json.AddMember("inGameTime", serializeInGameTime(), _allocator);
  _json.AddMember("roomRentalTracker", serializeRoomRentalTrackerState(), _allocator);
  _json.AddMember("latestNpcDialogueTrees", serializeLatestNpcDialogueTrees(), _allocator);
  _json.AddMember("storyFlags", serializeStoryFlags(), _allocator);
  _json.AddMember("friendship", serializeFriendship(), _allocator);
  _json.AddMember("homeStorage", serializeHomeStorage(), _allocator);
  _json.AddMember("homeDecor", serializeHomeDecor(), _allocator);
  _json.AddMember("homeMusic", serializeHomeMusic(), _allocator);
  _json.AddMember("meal", serializeMeal(), _allocator);
  _json.AddMember("hotkeys", serializeHotkeys(), _allocator);

  VGLOG(LOG_INFO, "Saving to save file [%s].", _saveFilePath.c_str());
  return json_util::saveToFile(_saveFilePath, _json);
}

bool GameState::canLoad(const fs::path& saveFilePath) {
  return isUsableSave(json_util::loadFromFile(saveFilePath));
}

bool GameState::load() {
  VGLOG(LOG_INFO, "Loading from save file [%s].", _saveFilePath.c_str());
  _json = json_util::loadFromFile(_saveFilePath);
  if (!isUsableSave(_json)) {
    VGLOG(LOG_ERR, "No usable save file: [%s].", _saveFilePath.c_str());
    return false;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  gmMgr->setNpcsAllowedToAct(false);

  // Leave nothing of the previous session behind: its party members are about to be
  // freed, and its delayed cmds must not run in this one (they may have been about
  // to resurrect the player after a boss fight). Its boss may be dying right now.
  if (gmMgr->getGameMap()) {
    gmMgr->getGameMap()->cancelBossFight();
  }
  SceneManager::the().getCurrentScene<GameScene>()->getConsole()->cancelDelayedCmds();
  SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager()->reset();
  gmMgr->getPlayer()->resurrect();
  gmMgr->getPlayer()->setRetainBodyIfKilled(false);

  // The player isn't really picking up these items, nor is anybody leaving the party.
  auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
  auto questHints = SceneManager::the().getCurrentScene<GameScene>()->getQuestHints();
  notifications->clear();
  questHints->clear();
  notifications->setMuted(true);
  questHints->setMuted(true);
  deserializePlayerState(_json["player"].GetObject());
  notifications->setMuted(false);
  questHints->setMuted(false);

  deserializeGameMapState(_json["gameMap"].GetObject());
  deserializeInGameTime(_json["inGameTime"].GetObject());
  deserializeRoomRentalTrackerState(_json["roomRentalTracker"].GetObject());
  deserializeLatestNpcDialogueTrees(_json["latestNpcDialogueTrees"].GetObject());
  deserializeHotkeys(_json["hotkeys"].GetObject());

  // Older saves don't have story flags.
  SceneManager::the().getCurrentScene<GameScene>()->getStoryFlags()->clear();
  if (_json.HasMember("storyFlags") && _json["storyFlags"].IsObject()) {
    deserializeStoryFlags(_json["storyFlags"]);
  }

  // Older saves don't have friendship.
  SceneManager::the().getCurrentScene<GameScene>()->getFriendship()->clear();
  if (_json.HasMember("friendship") && _json["friendship"].IsObject()) {
    deserializeFriendship(_json["friendship"]);
  }

  // Older saves don't have a home storage.
  SceneManager::the().getCurrentScene<GameScene>()->getHomeStorage()->setItemAmounts({});
  if (_json.HasMember("homeStorage") && _json["homeStorage"].IsArray()) {
    deserializeHomeStorage(_json["homeStorage"]);
  }

  // Older saves don't have a home decor.
  SceneManager::the().getCurrentScene<GameScene>()->getHomeDecor()->restore(/*isInitialized=*/false, {});
  if (_json.HasMember("homeDecor") && _json["homeDecor"].IsObject()) {
    deserializeHomeDecor(_json["homeDecor"]);
  }

  // Older saves don't have home music.
  SceneManager::the().getCurrentScene<GameScene>()->getHomeMusic()->setTrackId("");
  if (_json.HasMember("homeMusic") && _json["homeMusic"].IsString()) {
    deserializeHomeMusic(_json["homeMusic"]);
  }

  // Older saves don't have a meal.
  gmMgr->getPlayer()->clearMeal();
  if (_json.HasMember("meal") && _json["meal"].IsString()) {
    deserializeMeal(_json["meal"]);
  }

  auto hud = SceneManager::the().getCurrentScene<GameScene>()->getHud();
  hud->updateEquippedWeapon();
  hud->updateStatusBars();
  hud->updateMeal();

  // It may still list what belonged to the previous session.
  SceneManager::the().getCurrentScene<GameScene>()->getPauseMenu()->reset();
  return true;
}

rapidjson::Value GameState::serializeGameMapState() const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto gameMap = gmMgr->getGameMap();
  auto player = gmMgr->getPlayer();

  const b2Vec2& playerPos = player->getBody()->GetPosition();
  pair<float, float> playerPosPair{playerPos.x, playerPos.y};

  return json_util::serialize(_allocator,
                              make_pair("tmxTiledMapFilePath", gameMap->getTmxTiledMapFilePath()),
                              make_pair("npcSpawningBlacklist", gmMgr->_npcSpawningBlacklist),
                              make_pair("allPortalStates", gmMgr->_allOpenableObjectStates),
                              make_pair("activatedTriggers", gmMgr->_activatedTriggers),
                              make_pair("playerPos", playerPosPair));
}

void GameState::deserializeGameMapState(const rapidjson::Value& obj) const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  string tmxTiledMapFilePath;
  pair<float, float> playerPos{0, 0};

  json_util::deserialize(obj,
                         make_pair("tmxTiledMapFilePath", &tmxTiledMapFilePath),
                         make_pair("npcSpawningBlacklist", &gmMgr->_npcSpawningBlacklist),
                         make_pair("allPortalStates", &gmMgr->_allOpenableObjectStates),
                         make_pair("activatedTriggers", &gmMgr->_activatedTriggers),
                         make_pair("playerPos", &playerPos));

  gmMgr->loadGameMap(tmxTiledMapFilePath, [=](const GameMap*) {
    player->setPosition(playerPos.first, playerPos.second);

    const auto& playerParty = player->getParty();
    for (const auto ally : player->getAllies()) {
      const fs::path& jsonFilePath = ally->getCharacterProfile().jsonFilePath;
      if (auto waitLoc = playerParty->getWaitingMemberLocationInfo(jsonFilePath)) {
        if (waitLoc->tmxMapFilePath == tmxTiledMapFilePath) {
          ally->showOnMap(waitLoc->x * kPpm, waitLoc->y * kPpm);
        }
      } else {
        ally->showOnMap(playerPos.first * kPpm, playerPos.second * kPpm);
      }
    }
  });
}

rapidjson::Value GameState::serializePlayerState() const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  const auto& profile = gmMgr->getPlayer()->getCharacterProfile();

  return json_util::serialize(_allocator,
                              make_pair("name", profile.name),
                              make_pair("level", profile.level),
                              make_pair("exp", profile.exp),
                              make_pair("fullHealth", profile.fullHealth),
                              make_pair("fullStamina", profile.fullStamina),
                              make_pair("fullMagicka", profile.fullMagicka),
                              make_pair("health", profile.health),
                              make_pair("stamina", profile.stamina),
                              make_pair("magicka", profile.magicka),
                              make_pair("strength", profile.strength),
                              make_pair("dexterity", profile.dexterity),
                              make_pair("intelligence", profile.intelligence),
                              make_pair("luck", profile.luck),
                              make_pair("moveSpeed", profile.moveSpeed),
                              make_pair("jumpHeight", profile.jumpHeight),
                              make_pair("canDoubleJump", profile.canDoubleJump),
                              make_pair("attackForce", profile.attackForce),
                              make_pair("attackTime", profile.attackTime),
                              make_pair("attackRange", profile.attackRange),
                              make_pair("baseMeleeDamage", profile.baseMeleeDamage),
                              make_pair("inventory", serializeInventory(*gmMgr->getPlayer())),
                              make_pair("skills", serializePlayerSkills()),
                              make_pair("questBook", serializePlayerQuestBook()),
                              make_pair("party", serializePlayerParty()));
}

void GameState::deserializePlayerState(const rapidjson::Value& obj) const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto& profile = gmMgr->getPlayer()->getCharacterProfile();

  rapidjson::Value inventoryJsonObject;
  rapidjson::Value skillBookJsonObject;
  rapidjson::Value questBookJsonObject;
  rapidjson::Value partyJsonObject;

  json_util::deserialize(obj,
                         make_pair("name", &profile.name),
                         make_pair("level", &profile.level),
                         make_pair("exp", &profile.exp),
                         make_pair("fullHealth", &profile.fullHealth),
                         make_pair("fullStamina", &profile.fullStamina),
                         make_pair("fullMagicka", &profile.fullMagicka),
                         make_pair("health", &profile.health),
                         make_pair("stamina", &profile.stamina),
                         make_pair("magicka", &profile.magicka),
                         make_pair("strength", &profile.strength),
                         make_pair("dexterity", &profile.dexterity),
                         make_pair("intelligence", &profile.intelligence),
                         make_pair("luck", &profile.luck),
                         make_pair("moveSpeed", &profile.moveSpeed),
                         make_pair("jumpHeight", &profile.jumpHeight),
                         make_pair("canDoubleJump", &profile.canDoubleJump),
                         make_pair("attackForce", &profile.attackForce),
                         make_pair("attackTime", &profile.attackTime),
                         make_pair("attackRange", &profile.attackRange),
                         make_pair("baseMeleeDamage", &profile.baseMeleeDamage),
                         make_pair("inventory", &inventoryJsonObject),
                         make_pair("skills", &skillBookJsonObject),
                         make_pair("questBook", &questBookJsonObject),
                         make_pair("party", &partyJsonObject));

  deserializePlayerInventory(inventoryJsonObject);
  deserializePlayerSkills(skillBookJsonObject);
  deserializePlayerQuestBook(questBookJsonObject);
  deserializePlayerParty(partyJsonObject);
}

rapidjson::Value GameState::serializeInventory(const Character& character) const {
  map<string, int> items;
  for (const auto& [itemJsonFilePath, item] : character._items) {
    items.insert(std::make_pair(itemJsonFilePath, item->getAmount()));
  }

  vector<vector<string>> inventory(Item::Type::SIZE);
  for (int type = 0; type < Item::Type::SIZE; type++) {
    inventory[type].reserve(character._inventory[type].size());
    for (const auto item : character._inventory[type]) {
      inventory[type].push_back(item->getItemProfile().jsonFilePath);
    }
  }

  vector<string> equipmentSlots;
  equipmentSlots.reserve(Equipment::Type::SIZE);
  for (int type = 0; type < Equipment::Type::SIZE; type++) {
    Equipment* equipment = character._equipmentSlots[type];
    if (equipment) {
      equipmentSlots.push_back(equipment->getItemProfile().jsonFilePath);
    } else {
      equipmentSlots.push_back("");
    }
  }

  return json_util::serialize(_allocator,
                              make_pair("items", items),
                              make_pair("inventory", inventory),
                              make_pair("equipmentSlots", equipmentSlots),
                              make_pair("hasDefaultEquipment", true));  // see deserializePlayerParty()
}

void GameState::deserializePlayerInventory(const rapidjson::Value& obj) const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  player->getQuestBook().reset();
  deserializeInventory(obj, *player);
}

// Replaces everything that `character` has, including what it starts with.
void GameState::deserializeInventory(const rapidjson::Value& obj, Character& character) const {
  map<string, int> items;
  vector<vector<string>> inventory;
  vector<string> equipmentSlots;

  json_util::deserialize(obj,
                         make_pair("items", &items),
                         make_pair("inventory", &inventory),
                         make_pair("equipmentSlots", &equipmentSlots));

  character._equipmentSlots.fill(nullptr);
  for (auto& itemsOfType : character._inventory) {
    itemsOfType.clear();
  }
  character._items.clear();

  for (const auto& [itemJsonFilePath, amount] : items) {
    shared_ptr<Item> item = Item::create(itemJsonFilePath);
    if (!item) {
      continue;
    }
    item->setAmount(amount);
    character._items.insert(make_pair(itemJsonFilePath, std::move(item)));
  }

  // Older saves have fewer types of items.
  for (const auto& itemsOfType : inventory) {
    for (const auto& itemJsonFilePath : itemsOfType) {
      auto it = character._items.find(itemJsonFilePath);
      if (it == character._items.end()) {
        VGLOG(LOG_ERR, "Failed to find [%s] in the items of [%s].",
              itemJsonFilePath.c_str(), character.getCharacterProfile().name.c_str());
        continue;
      }
      character._inventory[it->second->getItemProfile().itemType].insert(it->second.get());
    }
  }

  const int numSlots = std::min<int>(Equipment::Type::SIZE, equipmentSlots.size());
  for (int type = 0; type < numSlots; type++) {
    const auto& equipmentJsonFilePath = equipmentSlots[type];
    if (equipmentJsonFilePath.empty()) {
      continue;
    }

    auto it = character._items.find(equipmentJsonFilePath);
    if (it == character._items.end()) {
      VGLOG(LOG_ERR, "Failed to find [%s] in the items of [%s].",
            equipmentJsonFilePath.c_str(), character.getCharacterProfile().name.c_str());
      continue;
    }
    auto equipment = dynamic_cast<Equipment*>(it->second.get());
    if (!equipment || equipment->getEquipmentProfile().equipmentType != type) {
      VGLOG(LOG_ERR, "[%s] can't be equipped in slot [%d].", equipmentJsonFilePath.c_str(), type);
      continue;
    }
    character._equipmentSlots[type] = equipment;
  }
  character.updateLook();
}

rapidjson::Value GameState::serializePlayerSkills() const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  vector<string> skills;
  for (const auto& skillsOfType : player->_skillBook) {  // in the order in which the player sees them
    for (const auto skill : skillsOfType) {
      skills.push_back(skill->getSkillProfile().jsonFilePath);
    }
  }

  return json_util::serialize(_allocator, make_pair("skills", skills));
}

void GameState::deserializePlayerSkills(const rapidjson::Value& obj) const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  vector<string> skills;
  json_util::deserialize(obj, make_pair("skills", &skills));

  player->_skills.clear();
  for (int type = 0; type < Skill::Type::SIZE; type++) {
    player->_skillBook[type].clear();
  }

  for (const auto& skillJsonFilePath : skills) {
    shared_ptr<Skill> skill = Skill::create(skillJsonFilePath, player);
    if (!skill) {
      continue;
    }
    // A damaged save may mention the same skill twice, and the second one isn't kept.
    if (!player->_skills.insert(make_pair(skillJsonFilePath, skill)).second) {
      continue;
    }
    player->_skillBook[skill->getSkillProfile().skillType].insert(skill.get());
  }
}

rapidjson::Value GameState::serializePlayerQuestBook() const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  vector<pair<string, int>> inProgressQuests;
  for (const auto quest : player->getQuestBook().getInProgressQuests()) {
    inProgressQuests.push_back({quest->getQuestProfile().jsonFilePath, quest->getCurrentStageIdx()});
  }

  vector<pair<string, int>> completedQuests;
  for (const auto quest : player->getQuestBook().getCompletedQuests()) {
    completedQuests.push_back({quest->getQuestProfile().jsonFilePath, quest->getCurrentStageIdx()});
  }

  // Kept apart from the lists above, so that their format stays the same.
  map<string, map<string, int>> progress;
  for (const auto quest : player->getQuestBook().getAllQuests()) {
    auto& questProgress = progress[quest->getQuestProfile().jsonFilePath];
    questProgress["questDescStageIdx"] = quest->getQuestDescStageIdx();
    if (quest->isCompleted()) {
      continue;
    }
    if (auto ko = dynamic_cast<KillTargetObjective*>(quest->getCurrentStage().objective.get())) {
      questProgress["killedAmount"] = ko->getCurrentAmount();
    }
  }

  return json_util::serialize(_allocator,
                              make_pair("inProgress", inProgressQuests),
                              make_pair("completed", completedQuests),
                              make_pair("progress", progress));
}

void GameState::deserializePlayerQuestBook(const rapidjson::Value& obj) const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  vector<pair<string, int>> inProgressQuests;
  vector<pair<string, int>> completedQuests;

  json_util::deserialize(obj,
                         make_pair("inProgress", &inProgressQuests),
                         make_pair("completed", &completedQuests));

  // Older saves don't have this.
  map<string, map<string, int>> progress;
  if (obj.HasMember("progress") && canExtract<map<string, map<string, int>>>(obj["progress"])) {
    json_util::deserialize(obj, make_pair("progress", &progress));
  }

  auto restoreQuestDesc = [&progress](Quest& quest) {
    const auto& questProgress = progress[quest.getQuestProfile().jsonFilePath];
    if (auto it = questProgress.find("questDescStageIdx"); it != questProgress.end()) {
      quest.setQuestDescFromStage(it->second);
      return;
    }
    for (int i = 0; i <= quest.getCurrentStageIdx(); i++) {
      quest.setQuestDescFromStage(i);
    }
  };

  // A damaged save may mention the same quest twice.
  auto isRestored = [player](const Quest* quest) {
    const auto quests = player->getQuestBook().getAllQuests();
    return std::find(quests.begin(), quests.end(), quest) != quests.end();
  };

  player->getQuestBook().reset();

  for (const auto& [questJsonFilePath, stageIdx] : inProgressQuests) {
    const optional<Quest*> quest = player->getQuestBook().getQuest(questJsonFilePath);
    if (!quest.has_value()) {
      VGLOG(LOG_ERR, "Failed to load quest [%s] from game save.", questJsonFilePath.c_str());
      continue;
    }
    if (isRestored(quest.value())) {
      continue;
    }
    quest.value()->_currentStageIdx = std::max(0, stageIdx);
    restoreQuestDesc(*quest.value());

    // The quest may have fewer stages than it had when the game was saved.
    if (quest.value()->isCompleted()) {
      player->getQuestBook()._completedQuests.push_back(quest.value());
      continue;
    }

    if (auto ko = dynamic_cast<KillTargetObjective*>(quest.value()->getCurrentStage().objective.get())) {
      const auto& questProgress = progress[questJsonFilePath];
      if (auto it = questProgress.find("killedAmount"); it != questProgress.end()) {
        ko->setCurrentAmount(it->second);
      }
    }
    player->getQuestBook()._inProgressQuests.push_back(quest.value());
  }

  for (const auto& [questJsonFilePath, stageIdx] : completedQuests) {
    const optional<Quest*> quest = player->getQuestBook().getQuest(questJsonFilePath);
    if (!quest.has_value()) {
      VGLOG(LOG_ERR, "Failed to load quest [%s] from game save.", questJsonFilePath.c_str());
      continue;
    }
    if (isRestored(quest.value())) {
      continue;
    }
    // Older saves may have the last stage reached here instead of the number of stages.
    quest.value()->_currentStageIdx = stageIdx;
    restoreQuestDesc(*quest.value());
    quest.value()->_currentStageIdx = static_cast<int>(quest.value()->getQuestProfile().stages.size());
    player->getQuestBook()._completedQuests.push_back(quest.value());
  }
}

rapidjson::Value GameState::serializePlayerParty() const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  list<string> alliesProfilesFilePaths;
  list<string> membersToRetainBodyIfKilled;
  for (const auto& member : player->getParty()->getMembers()) {
    alliesProfilesFilePaths.push_back(member->getCharacterProfile().jsonFilePath);
    if (member->shouldRetainBodyIfKilled()) {
      membersToRetainBodyIfKilled.push_back(member->getCharacterProfile().jsonFilePath);
    }
  }

  rapidjson::Value memberInventories(rapidjson::kObjectType);
  for (const auto& member : player->getParty()->getMembers()) {
    memberInventories.AddMember(rapidjson::Value{member->getCharacterProfile().jsonFilePath.c_str(), _allocator},
                                serializeInventory(*member),
                                _allocator);
  }

  auto alliesJsonObject
    = json_util::makeJsonObject(_allocator, alliesProfilesFilePaths);

  // A guest isn't saved, so after loading it's back to what it did before.
  auto locationInfos = player->getParty()->getWaitingMembersLocationInfos();
  if (const auto& guest = player->getParty()->_guest) {
    locationInfos.erase(guest->characterJsonFilePath);
    if (guest->prevLocationInfo) {
      locationInfos.insert({guest->characterJsonFilePath, *guest->prevLocationInfo});
    }
  }

  vector<rapidjson::Value> waitingMembersLocationInfos;
  for (const auto& [npcJsonFilePath, locInfo] : locationInfos) {
    auto obj = json_util::serialize(_allocator,
                                    make_pair("npcJsonFilePath", npcJsonFilePath),
                                    make_pair("tmxMapFilePath", locInfo.tmxMapFilePath),
                                    make_pair("x", locInfo.x),
                                    make_pair("y", locInfo.y));
    waitingMembersLocationInfos.push_back(std::move(obj));
  }

  return json_util::serialize(_allocator,
                              make_pair("members", std::move(alliesJsonObject)),
                              make_pair("membersToRetainBodyIfKilled", membersToRetainBodyIfKilled),
                              make_pair("waitingMembersLocationInfo", std::move(waitingMembersLocationInfos)),
                              make_pair("memberInventories", std::move(memberInventories)));
}

void GameState::deserializePlayerParty(const rapidjson::Value& obj) const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto playerParty = gmMgr->getPlayer()->getParty();

  list<string> alliesProfilesFilePaths;
  json_util::deserialize(obj, make_pair("members", &alliesProfilesFilePaths));

  playerParty->dismissAll(/*addToMap=*/false);
  for (const auto& jsonFilePath : alliesProfilesFilePaths) {
    if (playerParty->hasMember(jsonFilePath) || !isNpcFile(jsonFilePath)) {
      VGLOG(LOG_ERR, "Failed to load party member [%s] from game save.", jsonFilePath.c_str());
      continue;
    }
    playerParty->addMember(std::make_shared<Npc>(jsonFilePath));
  }

  // Older saves don't have this, so the members have what they start with.
  if (obj.HasMember("memberInventories") && obj["memberInventories"].IsObject()) {
    for (const auto& [jsonFilePath, inventoryObj] : obj["memberInventories"].GetObject()) {
      auto member = playerParty->getMember(jsonFilePath.GetString());
      if (!member || !isUsableInventory(inventoryObj)) {
        VGLOG(LOG_ERR, "Failed to load the inventory of [%s] from game save.", jsonFilePath.GetString());
        continue;
      }
      deserializeInventory(inventoryObj, *member);
      // Older saves are from before there was any default equipment. In the newer ones, a slot is
      // empty because something was taken off.
      if (!inventoryObj.HasMember("hasDefaultEquipment")) {
        member->wearDefaultEquipment();
      }
    }
  }

  // Older saves don't have this.
  if (obj.HasMember("membersToRetainBodyIfKilled") &&
      canExtract<vector<string>>(obj["membersToRetainBodyIfKilled"])) {
    list<string> membersToRetainBodyIfKilled;
    json_util::deserialize(obj, make_pair("membersToRetainBodyIfKilled", &membersToRetainBodyIfKilled));
    for (const auto& jsonFilePath : membersToRetainBodyIfKilled) {
      if (auto member = playerParty->getMember(jsonFilePath)) {
        member->setRetainBodyIfKilled(true);
      }
    }
  }

  list<rapidjson::Value> waitingMembersLocationInfo;
  json_util::deserialize(obj,
      make_pair("waitingMembersLocationInfo", &waitingMembersLocationInfo));

  playerParty->_guest.reset();
  playerParty->_waitingMembersLocationInfos.clear();
  for (const auto& locInfo : waitingMembersLocationInfo) {
    string npcJsonFilePath;
    Party::WaitingLocationInfo info;
    json_util::deserialize(locInfo,
        make_pair("npcJsonFilePath", &npcJsonFilePath),
        make_pair("tmxMapFilePath", &info.tmxMapFilePath),
        make_pair("x", &info.x),
        make_pair("y", &info.y));
    if (!isUsableMapFile(info.tmxMapFilePath)) {
      VGLOG(LOG_ERR, "[%s] can't wait in [%s], no such map.", npcJsonFilePath.c_str(), info.tmxMapFilePath.c_str());
      continue;
    }
    playerParty->_waitingMembersLocationInfos.insert(make_pair(npcJsonFilePath, info));
  }
}

rapidjson::Value GameState::serializeInGameTime() const {
  auto inGameTime = SceneManager::the().getCurrentScene<GameScene>()->getInGameTime();

  return json_util::serialize(_allocator,
                              make_pair("day", inGameTime->getDay()),
                              make_pair("hour", inGameTime->getHour()),
                              make_pair("minute", inGameTime->getMinute()),
                              make_pair("second", inGameTime->getSecond()),
                              make_pair("secondsElapsed", inGameTime->getSecondsElapsed()),
                              make_pair("deferredCmdsMinHeap", inGameTime->getDeferredCmdsMinHeap()));
}

void GameState::deserializeInGameTime(const rapidjson::Value& obj) const {
  int hour{};
  int minute{};
  int second{};
  uint64_t secondsElapsed{};
  vector<InGameTime::DeferredCmd> deferredCmdsMinHeap;

  json_util::deserialize(obj,
                         make_pair("hour", &hour),
                         make_pair("minute", &minute),
                         make_pair("second", &second),
                         make_pair("secondsElapsed", &secondsElapsed),
                         make_pair("deferredCmdsMinHeap", &deferredCmdsMinHeap));

  auto inGameTime = SceneManager::the().getCurrentScene<GameScene>()->getInGameTime();
  inGameTime->setDay(json_util::extract<int>(obj, "day", 1));  // older saves don't have this
  inGameTime->setHour(hour);
  inGameTime->setMinute(minute);
  inGameTime->setSecond(second);
  inGameTime->setSecondsElapsed(secondsElapsed);
  inGameTime->setdDeferredCmdsMinHeap(std::move(deferredCmdsMinHeap));
}

rapidjson::Value GameState::serializeRoomRentalTrackerState() const {
  auto roomRentalTracker = SceneManager::the().getCurrentScene<GameScene>()->getRoomRentalTracker();

  return json_util::serialize(_allocator,
                              make_pair("checkedInInns", roomRentalTracker->getCheckedInInns()));
}

void GameState::deserializeRoomRentalTrackerState(const rapidjson::Value& obj) const {
  unordered_set<string> checkedInInns;

  json_util::deserialize(obj, make_pair("checkedInInns", &checkedInInns));

  auto roomRentalTracker = SceneManager::the().getCurrentScene<GameScene>()->getRoomRentalTracker();
  roomRentalTracker->setCheckedInInns(std::move(checkedInInns));
}

rapidjson::Value GameState::serializeLatestNpcDialogueTrees() const {
  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();

  return json_util::serialize(_allocator,
                              make_pair("latestNpcDialogueTrees", dialogueMgr->_latestNpcDialogueTrees));
}

void GameState::deserializeLatestNpcDialogueTrees(const rapidjson::Value& obj) const {
  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();

  json_util::deserialize(obj, make_pair("latestNpcDialogueTrees", &dialogueMgr->_latestNpcDialogueTrees));
}

rapidjson::Value GameState::serializeStoryFlags() const {
  map<string, int> flags = SceneManager::the().getCurrentScene<GameScene>()->getStoryFlags()->getAll();
  return json_util::makeJsonObject(_allocator, flags);
}

void GameState::deserializeStoryFlags(const rapidjson::Value& obj) const {
  auto storyFlags = SceneManager::the().getCurrentScene<GameScene>()->getStoryFlags();

  for (const auto& flag : obj.GetObject()) {
    if (!flag.value.IsInt()) {
      VGLOG(LOG_ERR, "Failed to load story flag [%s] from game save.", flag.name.GetString());
      continue;
    }
    storyFlags->set(flag.name.GetString(), flag.value.GetInt());
  }
}

rapidjson::Value GameState::serializeFriendship() const {
  return SceneManager::the().getCurrentScene<GameScene>()->getFriendship()->serialize(_allocator);
}

void GameState::deserializeFriendship(const rapidjson::Value& obj) const {
  // The rest is checked by Friendship itself.
  rapidjson::Document usableObj;
  usableObj.CopyFrom(obj, usableObj.GetAllocator());
  if (usableObj.HasMember("villagers") && usableObj["villagers"].IsObject()) {
    for (auto& [id, stateObj] : usableObj["villagers"].GetObject()) {
      if (stateObj.IsObject() && stateObj.HasMember("givenItems") &&
          !canExtract<vector<string>>(stateObj["givenItems"])) {
        VGLOG(LOG_ERR, "Failed to load the gifts given to [%s] from game save.", id.GetString());
        stateObj.RemoveMember("givenItems");
      }
    }
  }
  SceneManager::the().getCurrentScene<GameScene>()->getFriendship()->deserialize(usableObj);
}

rapidjson::Value GameState::serializeHomeStorage() const {
  auto homeStorage = SceneManager::the().getCurrentScene<GameScene>()->getHomeStorage();
  return json_util::makeJsonObject(_allocator, homeStorage->getItemAmounts());
}

void GameState::deserializeHomeStorage(const rapidjson::Value& obj) const {
  auto homeStorage = SceneManager::the().getCurrentScene<GameScene>()->getHomeStorage();

  HomeStorage::ItemAmounts itemAmounts;
  for (const auto& itemAmount : obj.GetArray()) {
    if (!canExtract<HomeStorage::ItemAmounts::value_type>(itemAmount)) {
      VGLOG(LOG_ERR, "Failed to load an item of the home storage from game save.");
      continue;
    }
    itemAmounts.push_back(json_util::extractJsonObject<HomeStorage::ItemAmounts::value_type>(itemAmount));
  }
  homeStorage->setItemAmounts(itemAmounts);
}

rapidjson::Value GameState::serializeMeal() const {
  const auto& meal = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager()->getPlayer()->getMeal();
  return rapidjson::Value{meal ? meal->itemJsonFilePath.c_str() : "", _allocator};
}

void GameState::deserializeMeal(const rapidjson::Value& obj) const {
  const string itemJsonFilePath = obj.GetString();
  if (itemJsonFilePath.empty()) {
    return;
  }

  std::error_code ec;
  const unique_ptr<Item> item = fs::exists(itemJsonFilePath, ec) ? Item::create(itemJsonFilePath) : nullptr;
  const auto consumable = dynamic_cast<Consumable*>(item.get());
  if (!consumable) {
    VGLOG(LOG_ERR, "Failed to restore the meal [%s].", itemJsonFilePath.c_str());
    return;
  }
  SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager()->getPlayer()->setMeal(*consumable);
}

rapidjson::Value GameState::serializeHomeDecor() const {
  auto homeDecor = SceneManager::the().getCurrentScene<GameScene>()->getHomeDecor();

  rapidjson::Value pieces(rapidjson::kArrayType);
  for (const auto& piece : homeDecor->getPieces()) {
    pieces.PushBack(json_util::serialize(_allocator,
                                         make_pair("item", piece.itemJsonFilePath),
                                         make_pair("x", piece.x),
                                         make_pair("y", piece.y),
                                         make_pair("isFlipped", piece.isFlipped)),
                    _allocator);
  }

  rapidjson::Value obj(rapidjson::kObjectType);
  obj.AddMember("isInitialized", homeDecor->isInitialized(), _allocator);
  obj.AddMember("pieces", pieces, _allocator);
  return obj;
}

void GameState::deserializeHomeDecor(const rapidjson::Value& obj) const {
  auto homeDecor = SceneManager::the().getCurrentScene<GameScene>()->getHomeDecor();
  if (!obj.HasMember("pieces") || !obj["pieces"].IsArray()) {
    VGLOG(LOG_ERR, "Failed to load home decor from game save.");
    return;
  }

  vector<HomeDecor::Piece> pieces;
  for (const auto& pieceObj : obj["pieces"].GetArray()) {
    if (!hasAll<string>(pieceObj, {"item"}) || !hasAll<float>(pieceObj, {"x", "y"}) ||
        !hasAll<bool>(pieceObj, {"isFlipped"})) {
      VGLOG(LOG_ERR, "Failed to load a piece of furniture from game save.");
      continue;
    }
    HomeDecor::Piece piece;
    json_util::deserialize(pieceObj,
                           make_pair("item", &piece.itemJsonFilePath),
                           make_pair("x", &piece.x),
                           make_pair("y", &piece.y),
                           make_pair("isFlipped", &piece.isFlipped));
    pieces.push_back(std::move(piece));
  }
  homeDecor->restore(json_util::extract<bool>(obj, "isInitialized", false), pieces);
}

rapidjson::Value GameState::serializeHomeMusic() const {
  const string& trackId = SceneManager::the().getCurrentScene<GameScene>()->getHomeMusic()->getTrackId();
  return rapidjson::Value{trackId.c_str(), _allocator};
}

void GameState::deserializeHomeMusic(const rapidjson::Value& obj) const {
  SceneManager::the().getCurrentScene<GameScene>()->getHomeMusic()->setTrackId(obj.GetString());
}

rapidjson::Value GameState::serializeHotkeys() const {
  auto hotkeyMgr = SceneManager::the().getCurrentScene<GameScene>()->getHotkeyManager();

  vector<string> hotkeys(hotkeyMgr->_hotkeys.size());
  for (int i = 0; i < static_cast<int>(hotkeyMgr->_hotkeys.size()); i++) {
    if (auto skill = dynamic_pointer_cast<Skill>(hotkeyMgr->_hotkeys[i].lock())) {
      hotkeys[i] = skill->getSkillProfile().jsonFilePath.native();
    }
  }

  return json_util::serialize(_allocator, make_pair("hotkeys", hotkeys));
}

void GameState::deserializeHotkeys(const rapidjson::Value& obj) const {
  auto hotkeyMgr = SceneManager::the().getCurrentScene<GameScene>()->getHotkeyManager();
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  vector<string> hotkeys(hotkeyMgr->_hotkeys.size());
  json_util::deserialize(obj, make_pair("hotkeys", &hotkeys));

  const int numHotkeys = std::min(hotkeys.size(), hotkeyMgr->_hotkeys.size());
  for (int i = 0; i < numHotkeys; i++) {
    const string& jsonFilePath = hotkeys[i];
    auto skill = player->getSkill(jsonFilePath);
    if (!skill) {
      VGLOG(LOG_ERR, "Failed to get skill [%s]", jsonFilePath.c_str());
      continue;
    }

    HotkeyManager::BindableKeys key = static_cast<HotkeyManager::BindableKeys>(i);
    hotkeyMgr->setHotkeyAction(HotkeyManager::kBindableKeys[key], skill->shared_from_this());
  }
}

}  // namespace requiem
