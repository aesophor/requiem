// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "GameState.h"

#include <vector>

#include "character/Npc.h"
#include "quest/KillTargetObjective.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/JsonUtil.h"

using namespace std;

namespace requiem {

namespace {

bool isUsableSave(const rapidjson::Document& json) {
  if (json.HasParseError() || !json.IsObject()) {
    return false;
  }
  for (const auto key : {"player", "gameMap", "inGameTime", "roomRentalTracker", "latestNpcDialogueTrees", "hotkeys"}) {
    if (!json.HasMember(key) || !json[key].IsObject()) {
      return false;
    }
  }
  return true;
}

}  // namespace

void GameState::save() {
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
  json_util::saveToFile(_saveFilePath, _json);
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
  notifications->setMuted(true);
  deserializePlayerState(_json["player"].GetObject());
  notifications->setMuted(false);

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
                              make_pair("inventory", serializePlayerInventory()),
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

rapidjson::Value GameState::serializePlayerInventory() const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  map<string, int> items;
  for (const auto& [itemJsonFilePath, item] : player->_items) {
    items.insert(std::make_pair(itemJsonFilePath, item->getAmount()));
  }

  vector<vector<string>> inventory(Item::Type::SIZE);
  for (int type = 0; type < Item::Type::SIZE; type++) {
    inventory[type].reserve(player->_inventory[type].size());
    for (const auto item : player->_inventory[type]) {
      inventory[type].push_back(item->getItemProfile().jsonFilePath);
    }
  }

  vector<string> equipmentSlots;
  equipmentSlots.reserve(Equipment::Type::SIZE);
  for (int type = 0; type < Equipment::Type::SIZE; type++) {
    Equipment* equipment = player->_equipmentSlots[type];
    if (equipment) {
      equipmentSlots.push_back(equipment->getItemProfile().jsonFilePath);
    } else {
      equipmentSlots.push_back("");
    }
  }

  return json_util::serialize(_allocator,
                              make_pair("items", items),
                              make_pair("inventory", inventory),
                              make_pair("equipmentSlots", equipmentSlots));
}

void GameState::deserializePlayerInventory(const rapidjson::Value& obj) const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  map<string, int> items;
  vector<vector<string>> inventory;
  vector<string> equipmentSlots;

  json_util::deserialize(obj,
                         make_pair("items", &items),
                         make_pair("inventory", &inventory),
                         make_pair("equipmentSlots", &equipmentSlots));

  // Unequipping adds the item back to the inventory, which must not
  // advance the quests of the previous session.
  player->getQuestBook().reset();
  for (int type = 0; type < Equipment::Type::SIZE; type++) {
    player->unequip(static_cast<Equipment::Type>(type), /*audio=*/false);
  }

  player->_items.clear();
  for (const auto& [itemJsonFilePath, amount] : items) {
    shared_ptr<Item> item = Item::create(itemJsonFilePath);
    item->setAmount(amount);
    player->_items.insert(make_pair(itemJsonFilePath, std::move(item)));
  }

  for (int type = 0; type < Item::Type::SIZE; type++) {
    player->_inventory[type].clear();
    // Older saves have fewer types of items.
    if (type >= static_cast<int>(inventory.size())) {
      continue;
    }
    for (const auto& itemJsonFilePath : inventory[type]) {
      auto it = player->_items.find(itemJsonFilePath);
      if (it == player->_items.end()) {
        VGLOG(LOG_ERR, "Failed to find [%s] in player's items.", itemJsonFilePath.c_str());
        continue;
      }
      player->_inventory[type].insert(it->second.get());
    }
  }

  for (int type = 0; type < Equipment::Type::SIZE; type++) {
    const auto& equipmentJsonFilePath = equipmentSlots[type];
    if (equipmentJsonFilePath == "") {
      player->_equipmentSlots[type] = nullptr;
      continue;
    }

    auto it = player->_items.find(equipmentJsonFilePath);
    if (it == player->_items.end()) {
      VGLOG(LOG_ERR, "Failed to find [%s] in player's items.", equipmentJsonFilePath.c_str());
      continue;
    }
    auto equipment = dynamic_cast<Equipment*>(it->second.get());
    if (!equipment) {
      VGLOG(LOG_ERR, "[%s] is not an equipment.", equipmentJsonFilePath.c_str());
      continue;
    }
    player->_equipmentSlots[type] = equipment;
  }
}

rapidjson::Value GameState::serializePlayerSkills() const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();

  vector<string> skills;
  for (const auto& [skillJsonFilePath, _] : player->_skills) {
    skills.push_back(skillJsonFilePath);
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
    player->_skills.insert(make_pair(skillJsonFilePath, skill));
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
  if (obj.HasMember("progress")) {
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

  player->getQuestBook().reset();

  for (const auto& [questJsonFilePath, stageIdx] : inProgressQuests) {
    const optional<Quest*> quest = player->getQuestBook().getQuest(questJsonFilePath);
    if (!quest.has_value()) {
      VGLOG(LOG_ERR, "Failed to load quest [%s] from game save.", questJsonFilePath.c_str());
      continue;
    }
    quest.value()->_currentStageIdx = stageIdx;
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
                              make_pair("waitingMembersLocationInfo", std::move(waitingMembersLocationInfos)));
}

void GameState::deserializePlayerParty(const rapidjson::Value& obj) const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto playerParty = gmMgr->getPlayer()->getParty();

  list<string> alliesProfilesFilePaths;
  json_util::deserialize(obj, make_pair("members", &alliesProfilesFilePaths));

  playerParty->dismissAll(/*addToMap=*/false);
  for (const auto& jsonFilePath : alliesProfilesFilePaths) {
    playerParty->addMember(std::make_shared<Npc>(jsonFilePath));
  }

  // Older saves don't have this.
  if (obj.HasMember("membersToRetainBodyIfKilled")) {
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
  SceneManager::the().getCurrentScene<GameScene>()->getFriendship()->deserialize(obj);
}

rapidjson::Value GameState::serializeHomeStorage() const {
  auto homeStorage = SceneManager::the().getCurrentScene<GameScene>()->getHomeStorage();
  return json_util::makeJsonObject(_allocator, homeStorage->getItemAmounts());
}

void GameState::deserializeHomeStorage(const rapidjson::Value& obj) const {
  auto homeStorage = SceneManager::the().getCurrentScene<GameScene>()->getHomeStorage();
  homeStorage->setItemAmounts(json_util::extractJsonObject<HomeStorage::ItemAmounts>(obj));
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

  for (int i = 0; i < static_cast<int>(hotkeys.size()); i++) {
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
