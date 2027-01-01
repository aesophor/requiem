// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "CommandHandler.h"

#include <memory>

#include "Audio.h"
#include "character/Player.h"
#include "character/Npc.h"
#include "gameplay/DialogueTree.h"
#include "item/Item.h"
#include "item/Key.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/ChoiceWindow.h"
#include "ui/Shade.h"
#include "ui/cooking/CookingWindow.h"
#include "ui/trade/TradeWindow.h"
#include "util/JsonUtil.h"
#include "util/StringUtil.h"
#include "util/Logger.h"

using namespace std;
USING_NS_AX;

namespace requiem {

namespace {

using CmdTable = unordered_map<string, void (CommandHandler::*)(const vector<string>&)>;

constexpr char kDefaultErrMsg[] = "Unable to parse this line";

constexpr char kHomeMapAlias[] = "riverside_home";
constexpr float kDinnerGuestX = 230.0f;  // next to the workbench

// Extract the cmds in json[key]["exec"]. Both keys are optional.
// @return false if json is malformed.
bool extractExec(const rapidjson::Document& json, const char* key, vector<string>& cmds) {
  if (!json.HasMember(key)) {
    return true;
  }
  if (!json[key].IsObject()) {
    return false;
  }
  if (!json[key].HasMember("exec")) {
    return true;
  }
  if (!json[key]["exec"].IsArray()) {
    return false;
  }

  for (const auto& cmd : json[key]["exec"].GetArray()) {
    if (!cmd.IsString()) {
      return false;
    }
    cmds.push_back(cmd.GetString());
  }
  return true;
}

// @param target: "player", or the json file of a party member or of an npc on the current map
Character* findCharacter(const string& target) {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player || target == "player") {
    return player;
  }
  if (auto member = player->getParty()->getMember(target)) {
    return member;
  }
  for (const auto& actor : gmMgr->getGameMap()->getDynamicActors()) {
    auto npc = dynamic_cast<Npc*>(actor.get());
    if (npc && npc->getCharacterProfile().jsonFilePath == target) {
      return npc;
    }
  }
  return nullptr;
}

}  // namespace

bool CommandHandler::handle(const string& cmd, bool showNotification) {
  if (cmd.empty()) {
    return false;
  }

  const vector<string> args = string_util::parseArgs(cmd);
  if (args.empty()) {
    return false;
  }

  _success = false;
  _isCheckFailed = false;
  _errMsg = kDefaultErrMsg;

  static const CmdTable cmdTable = {
    {cmd::kEcho,               &CommandHandler::echo               },
    {cmd::kDelayExec,          &CommandHandler::delayExec          },
    {cmd::kSetBgmVolume,       &CommandHandler::setBgmVolume       },
    {cmd::kStartQuest,         &CommandHandler::startQuest         },
    {cmd::kSetStage,           &CommandHandler::setStage           },
    {cmd::kAddItem,            &CommandHandler::addItem            },
    {cmd::kRemoveItem,         &CommandHandler::removeItem         },
    {cmd::kEquip,              &CommandHandler::equip              },
    {cmd::kUnequip,            &CommandHandler::unequip            },
    {cmd::kAddGold,            &CommandHandler::addGold            },
    {cmd::kRemoveGold,         &CommandHandler::removeGold         },
    {cmd::kAddSkill,           &CommandHandler::addSkill           },
    {cmd::kRemoveSkill,        &CommandHandler::removeSkill        },
    {cmd::kUpdateDialogueTree, &CommandHandler::updateDialogueTree },
    {cmd::kClearDialogueTree,  &CommandHandler::clearDialogueTree  },
    {cmd::kJoinPlayerParty,    &CommandHandler::joinPlayerParty    },
    {cmd::kLeavePlayerParty,   &CommandHandler::leavePlayerParty   },
    {cmd::kPartyMemberWait,    &CommandHandler::partyMemberWait    },
    {cmd::kPartyMemberWaitAt,  &CommandHandler::partyMemberWaitAt  },
    {cmd::kPartyMemberFollow,  &CommandHandler::partyMemberFollow  },
    {cmd::kDinnerGuest,        &CommandHandler::dinnerGuest        },
    {cmd::kTrade,              &CommandHandler::trade              },
    {cmd::kKill,               &CommandHandler::kill               },
    {cmd::kInteract,           &CommandHandler::interact           },
    {cmd::kNarrate,            &CommandHandler::narrate            },
    {cmd::kRest,               &CommandHandler::rest               },
    {cmd::kRentRoomCheckIn,    &CommandHandler::rentRoomCheckIn    },
    {cmd::kRentRoomCheckOut,   &CommandHandler::rentRoomCheckOut   },
    {cmd::kBeginBossFight,     &CommandHandler::beginBossFight     },
    {cmd::kSetInGameTime,      &CommandHandler::setInGameTime      },
    {cmd::kLoadGameMap,        &CommandHandler::loadGameMap        },
    {cmd::kMoveToPos,          &CommandHandler::moveToPos          },
    {cmd::kSetPos,             &CommandHandler::setPos             },
    {cmd::kRetainBodyIfKilled, &CommandHandler::retainBodyIfKilled },
    {cmd::kResurrect,          &CommandHandler::resurrect          },
    {cmd::kSetFlag,            &CommandHandler::setFlag            },
    {cmd::kAddFlag,            &CommandHandler::addFlag            },
    {cmd::kCheckFlag,          &CommandHandler::checkFlag          },
    {cmd::kMarkDaily,          &CommandHandler::markDaily          },
    {cmd::kAddFriendship,      &CommandHandler::addFriendship      },
    {cmd::kHomeBed,            &CommandHandler::homeBed            },
    {cmd::kHomeStorage,        &CommandHandler::homeStorage        },
    {cmd::kCook,               &CommandHandler::cook               },
    {cmd::kHomeMusic,          &CommandHandler::homeMusic          },
    {cmd::kGoHome,             &CommandHandler::goHome             },
  };

  // Execute the corresponding command handler from _cmdTable.
  // The obtained value from _cmdTable is a class member function pointer.
  CmdTable::const_iterator it = cmdTable.find(args[0]);
  if (it != cmdTable.end()) {
    VGLOG(LOG_INFO, "Executing cmd: [%s].", cmd.c_str());
    (this->*((*it).second))(args);
  } else {
    setError("unknown command");
  }

  if (!_success) {
    _errMsg = args[0] + ": " + _errMsg;
    if (_isCheckFailed) {
      VGLOG(LOG_INFO, "%s", _errMsg.c_str());
    } else {
      VGLOG(LOG_ERR, "%s", _errMsg.c_str());
    }
  }

  if (showNotification) {
    auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
    notifications->show((_success) ? cmd : _errMsg);
  }

  return _success;
}

void CommandHandler::setSuccess() {
  _success = true;
  _isCheckFailed = false;
}

void CommandHandler::setError(const string& errMsg) {
  _success = false;
  _isCheckFailed = false;
  _errMsg = errMsg;
}

void CommandHandler::setCheckFailed(const string& msg) {
  _success = false;
  _isCheckFailed = true;
  _errMsg = msg;
}

void CommandHandler::echo(const std::vector<std::string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <string>", args[0].c_str()));
    return;
  }

  auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
  notifications->show(args[1]);
  setSuccess();
}

void CommandHandler::delayExec(const vector<string>& args) {
  if (args.size() < 3) {
    setError(string_util::format("Usage: %s <delaySec> <cmds...>", args[0].c_str()));
    return;
  }

  float delaySec = 0;
  try {
    delaySec = std::stof(args[1]);
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, delayedMs: [%s]", args[1].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, delayedMs: [%s]", args[1].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  for (int i = 2; i < static_cast<int>(args.size()); i++) {
    const string& cmd = args[i];
    CallbackManager::the().runAfter([this, cmd, sessionId = _sessionId](const CallbackManager::CallbackId) {
      if (sessionId != _sessionId) {
        return;
      }
      handle(cmd, /*showNotification=*/false);
    }, delaySec);
  }

  setSuccess();
}

void CommandHandler::setBgmVolume(const std::vector<std::string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <volume>", args[0].c_str()));
    return;
  }

  float volume{0};
  try {
    volume = std::stof(args[1]);
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, volume: [%s]", args[1].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, volume: [%s]", args[1].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  if (volume < 0 || volume > 100) {
    setError("Volume must be set between [0,100]");
    return;
  }

  Audio::the().setBgmVolume(volume / 100);
  setSuccess();
}

void CommandHandler::startQuest(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <quest>", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  if (!player->getQuestBook().startQuest(args[1])) {
    setError(string_util::format("Failed to start quest: [%s]", args[1].c_str()));
    return;
  }
  setSuccess();
}

void CommandHandler::setStage(const vector<string>& args) {
  if (args.size() < 3) {
    setError(string_util::format("Usage: %s <quest> <stageIdx>", args[0].c_str()));
    return;
  }

  int stageIdx = 0;
  try {
    stageIdx = std::stoi(args[2]);
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, stageIdx: [%s]", args[2].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, stageIdx: [%s]", args[2].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  if (!player->getQuestBook().setStage(args[1], stageIdx)) {
    setError(string_util::format("Failed to set the stage of quest [%s]", args[1].c_str()));
    return;
  }
  setSuccess();
}

void CommandHandler::addItem(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <itemJsonFilePath> [amount]", args[0].c_str()));
    return;
  }

  int amount = 1;
  if (args.size() >= 3) {
    try {
      amount = std::stoi(args[2]);
    } catch (const invalid_argument& ex) {
      setError(string_util::format("Invalid argument, amount: [%s]", args[2].c_str()));
      return;
    } catch (const out_of_range& ex) {
      setError(string_util::format("Out of range, amount: [%s]", args[2].c_str()));
      return;
    } catch (...) {
      setError("Unknown error");
      return;
    }
  }

  if (amount <= 0) {
    setError(string_util::format("Invalid argument, amount: [%d] has to be at least 1", amount));
    return;
  }

  unique_ptr<Item> item = Item::create(args[1]);
  if (!item) {
    setError(string_util::format("No such item: [%s]", args[1].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  if (!player->addItem(std::move(item), amount)) {
    setError(string_util::format("Failed to add item [%s] with amount [%d] to player",
                                 args[1].c_str(), amount));
    return;
  }
  setSuccess();
}

void CommandHandler::removeItem(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <itemJsonFilePath> [amount]", args[0].c_str()));
    return;
  }

  int amount = 1;
  if (args.size() >= 3) {
    try {
      amount = std::stoi(args[2]);
    } catch (const invalid_argument& ex) {
      setError(string_util::format("Invalid argument, amount: [%s]", args[2].c_str()));
      return;
    } catch (const out_of_range& ex) {
      setError(string_util::format("Out of range, amount: [%s]", args[2].c_str()));
      return;
    } catch (...) {
      setError("Unknown error");
      return;
    }
  }

  if (amount <= 0) {
    setError(string_util::format("Invalid argument, amount: [%d] has to be at least 1", amount));
    return;
  }

  unique_ptr<Item> item = Item::create(args[1]);
  if (!item) {
    setError(string_util::format("No such item: [%s]", args[1].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  if (!player->removeItem(item.get(), amount)) {
    setError(string_util::format("Failed to remove item [%s] with amount [%d] from player",
                                 args[1].c_str(), amount));
    return;
  }
  setSuccess();
}

void CommandHandler::equip(const vector<string>& args) {
  if (args.size() < 3) {
    setError(string_util::format("Usage: %s <player|characterJsonFilePath> <itemJsonFilePath>", args[0].c_str()));
    return;
  }

  Character* character = findCharacter(args[1]);
  if (!character) {
    setError(string_util::format("No such character here: [%s]", args[1].c_str()));
    return;
  }

  shared_ptr<Item> item = Item::create(args[2]);
  if (!dynamic_cast<Equipment*>(item.get())) {
    setError(string_util::format("No such equipment: [%s]", args[2].c_str()));
    return;
  }

  for (const auto wornEquipment : character->getEquipmentSlots()) {
    if (wornEquipment && wornEquipment->getItemProfile().jsonFilePath == args[2]) {
      setSuccess();
      return;
    }
  }

  // Those who don't have it get one.
  if (character->getItemAmount(args[2]) == 0) {
    character->addItem(item, 1);
  }
  for (const auto ownedItem : character->getInventory()[Item::Type::EQUIPMENT]) {
    if (ownedItem->getItemProfile().jsonFilePath == args[2]) {
      character->equip(static_cast<Equipment*>(ownedItem));
      setSuccess();
      return;
    }
  }
  setError(string_util::format("[%s] doesn't have [%s]", args[1].c_str(), args[2].c_str()));
}

void CommandHandler::unequip(const vector<string>& args) {
  if (args.size() < 3) {
    setError(string_util::format("Usage: %s <player|characterJsonFilePath> <itemJsonFilePath|WEAPON|HEADGEAR|...>", args[0].c_str()));
    return;
  }

  Character* character = findCharacter(args[1]);
  if (!character) {
    setError(string_util::format("No such character here: [%s]", args[1].c_str()));
    return;
  }

  for (int type = 0; type < Equipment::Type::SIZE; type++) {
    const Equipment* equipment = character->getEquipmentSlots()[type];
    if (equipment && (equipment->getItemProfile().jsonFilePath == args[2] || Equipment::kEquipmentTypeStr[type] == args[2])) {
      character->unequip(static_cast<Equipment::Type>(type));
      setSuccess();
      return;
    }
  }
  setError(string_util::format("[%s] doesn't wear [%s]", args[1].c_str(), args[2].c_str()));
}

void CommandHandler::addGold(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <amount>", args[0].c_str()));
    return;
  }

  int amount = 1;
  try {
    amount = std::stoi(args[1]);
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, amount: [%s]", args[1].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, amount: [%s]", args[1].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  if (amount <= 0) {
    setError(string_util::format("Invalid argument, amount: [%d] has to be at least 1", amount));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  player->addGold(amount);
  setSuccess();
}

void CommandHandler::removeGold(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <amount>", args[0].c_str()));
    return;
  }

  int amount = 1;
  try {
    amount = std::stoi(args[1]);
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, amount: [%s]", args[1].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, amount: [%s]", args[1].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  if (amount <= 0) {
    setError(string_util::format("Invalid argument, amount: [%d] has to be at least 1", amount));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }
  if (player->getGoldBalance() < amount) {
    setError("Failed to remove gold, since player has insufficient gold.");
    return;
  }

  player->removeGold(amount);
  setSuccess();
}

void CommandHandler::addSkill(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <skillJsonFilePath>", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  const fs::path skillJsonFilePath{args[1]};
  shared_ptr<Skill> skill = Skill::create(skillJsonFilePath, player);
  if (!skill) {
    setError(string_util::format("No such skill: [%s]", skillJsonFilePath.c_str()));
    return;
  }
  if (!player->addSkill(std::move(skill))) {
    setError(string_util::format("Failed to add skill [%s], already added", skillJsonFilePath.c_str()));
    return;
  }

  setSuccess();
}

void CommandHandler::removeSkill(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <skillJsonFilePath>", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  const fs::path skillJsonFilePath{args[1]};
  Skill* skill = player->getSkill(skillJsonFilePath);
  if (!skill) {
    setError(string_util::format("Failed to remove skill [%s], not learned yet.", skillJsonFilePath.c_str()));
    return;
  }
  if (!player->removeSkill(skill)) {
    setError(string_util::format("Failed to remove skill [%s].", skillJsonFilePath.c_str()));
    return;
  }

  setSuccess();
}

void CommandHandler::updateDialogueTree(const vector<string>& args) {
  if (args.size() < 3) {
    setError(string_util::format("Usage: %s <npcJsonFilePath> <dialogueTreeJson>", args[0].c_str()));
    return;
  }

  const rapidjson::Document json = json_util::loadFromFile(args[2]);
  if (!json.IsObject() || !json.HasMember("isQuestDialogueTree")) {
    setError(string_util::format("No such dialogue tree: [%s]", args[2].c_str()));
    return;
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  dialogueMgr->setLatestNpcDialogueTree(args[1], args[2]);
  setSuccess();
}

void CommandHandler::clearDialogueTree(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <npcJsonFilePath>", args[0].c_str()));
    return;
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  dialogueMgr->clearLatestNpcDialogueTree(args[1]);
  setSuccess();
}

void CommandHandler::joinPlayerParty(const vector<string>& args) {
  if (args.size() < 1) {
    setError(string_util::format("Usage: %s", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Player* player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  Npc* targetNpc = dialogueMgr->getTargetNpc();
  if (!targetNpc) {
    setError("Failed to get target npc from dialogue manager");
    return;
  }
  if (targetNpc->isPlayerLeaderOfParty()) {
    setError(string_util::format("Failed to make npc [%s] join the player's party, "
                                 "since it has already joined the player's party.",
                                 targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }

  if (!targetNpc->getBody()) {
    setError(string_util::format("Failed to recruit [%s], it isn't on the current map", targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }

  player->getParty()->recruit(targetNpc);
  setSuccess();
}

void CommandHandler::leavePlayerParty(const vector<string>& args) {
  if (args.size() < 1) {
    setError(string_util::format("Usage: %s", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Player* player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  Npc* targetNpc = dialogueMgr->getTargetNpc();
  if (!targetNpc) {
    setError("Failed to get target npc from dialogue manager");
    return;
  }
  if (!targetNpc->isPlayerLeaderOfParty()) {
     setError(string_util::format("Failed to make npc [%s] leave the player's party, "
                                  "since it not joined player's party yet.",
                                 targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }

  player->getParty()->dismiss(targetNpc);
  setSuccess();
}

void CommandHandler::partyMemberWait(const vector<string>& args) {
  if (args.size() < 1) {
    setError(string_util::format("Usage: %s", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Player* player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  Npc* targetNpc = dialogueMgr->getTargetNpc();
  if (!targetNpc) {
    setError("Failed to get target npc from dialogue manager");
    return;
  }
  if (!targetNpc->isPlayerLeaderOfParty()) {
    setError(string_util::format("Failed to make npc [%s] wait for the player, "
                                 "since it has not joined player's party yet.",
                                 targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }
  if (player->getParty()->getWaitingMemberLocationInfo(targetNpc->getCharacterProfile().jsonFilePath)) {
    setError(string_util::format("Failed to make npc [%s] wait for the player, "
                                 "since it is already waiting for the player.",
                                 targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }

  if (!targetNpc->getBody()) {
    setError(string_util::format("Failed to ask to wait [%s], it isn't on the current map", targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }

  player->getParty()->askMemberToWait(targetNpc);
  setSuccess();
}

void CommandHandler::partyMemberWaitAt(const vector<string>& args) {
  if (args.size() < 4) {
    setError(string_util::format("Usage: %s <tmxMapFilePath> <x> <y>", args[0].c_str()));
    return;
  }

  float x = 0;
  try {
    x = std::stof(args[2]) / kPpm;
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, amount: [%s]", args[2].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, amount: [%s]", args[2].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  float y = 0;
  try {
    y = std::stof(args[3]) / kPpm;
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, amount: [%s]", args[3].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, amount: [%s]", args[3].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Player* player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  Npc* targetNpc = dialogueMgr->getTargetNpc();
  if (!targetNpc) {
    setError("Failed to get target npc from dialogue manager");
    return;
  }
  if (!targetNpc->isPlayerLeaderOfParty()) {
    setError(string_util::format("Failed to make npc [%s] wait for the player, "
                                 "since it has not joined player's party yet.",
                                 targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }
  if (player->getParty()->getWaitingMemberLocationInfo(targetNpc->getCharacterProfile().jsonFilePath)) {
    setError(string_util::format("Failed to make npc [%s] wait for the player, "
                                 "since it is already waiting for the player.",
                                 targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }

  const string& tmxMapFilePath{args[1]};
  error_code ec;
  if (!fs::exists(tmxMapFilePath, ec)) {
    setError(string_util::format("No such map: [%s]", tmxMapFilePath.c_str()));
    return;
  }
  player->getParty()->askMemberToWait(targetNpc, tmxMapFilePath, x, y);
  setSuccess();
}

void CommandHandler::partyMemberFollow(const vector<string>& args) {
  if (args.size() > 2) {
    setError(string_util::format("Usage: %s [npcJsonFilePath]", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Player* player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  // Bring the given member back to the player, no matter where it's waiting (if it's waiting at all).
  if (args.size() == 2) {
    Character* member = player->getParty()->getMember(args[1]);
    if (!member) {
      setError(string_util::format("Failed to make [%s] follow the player, not in the player's party", args[1].c_str()));
      return;
    }
    if (player->getParty()->getWaitingMemberLocationInfo(args[1])) {
      player->getParty()->askMemberToFollow(member);
    }
    if (!member->getBody() && player->getBody()) {
      const b2Vec2& playerPos = player->getBody()->GetPosition();
      member->showOnMap(playerPos.x * kPpm, playerPos.y * kPpm);
    }
    setSuccess();
    return;
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  Npc* targetNpc = dialogueMgr->getTargetNpc();
  if (!targetNpc) {
    setError("Failed to get target npc from dialogue manager");
    return;
  }
  if (!targetNpc->isPlayerLeaderOfParty()) {
    setError(string_util::format("Failed to make npc [%s] follow the player, "
                                 "since it has not joined player's party yet.",
                                 targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }
  if (!player->getParty()->getWaitingMemberLocationInfo(targetNpc->getCharacterProfile().jsonFilePath)) {
    setError(string_util::format("Failed to make npc [%s] follow the player, "
                                 "since it is not waiting for the player.",
                                 targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }

  player->getParty()->askMemberToFollow(targetNpc);
  setSuccess();
}

void CommandHandler::dinnerGuest(const vector<string>& args) {
  if (args.size() != 2) {
    setError(string_util::format("Usage: %s <npcJsonFilePath>", args[0].c_str()));
    return;
  }

  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  Player* player = scene->getGameMapManager()->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  if (!scene->getStoryFlags()->get("home_entered")) {
    setError("The player hasn't moved into the house yet.");
    return;
  }

  Character* member = player->getParty()->getMember(args[1]);
  if (!member) {
    setError(string_util::format("Failed to invite [%s], not in the player's party", args[1].c_str()));
    return;
  }

  const auto homeDecor = scene->getHomeDecor();
  const float y = homeDecor->getFloorY() + member->getCharacterProfile().bodyHeight / 2.0f;
  player->getParty()->inviteGuest(member, homeDecor->getTmxMapFilePath(), kDinnerGuestX / kPpm, y / kPpm);
  setSuccess();
}

void CommandHandler::trade(const vector<string>& args) {
  if (args.size() < 1) {
    setError(string_util::format("Usage: %s", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Player* player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  Npc* targetNpc = dialogueMgr->getTargetNpc();
  if (!targetNpc) {
    setError("Failed to get target npc from dialogue manager");
    return;
  }
  if (!targetNpc->getNpcProfile().isTradable) {
    setError(string_util::format("Failed to trade with npc [%s], since it is not tradable.",
                                 targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }

  targetNpc->beginTrade();
  setSuccess();
}

void CommandHandler::kill(const vector<string>& args) {
  if (args.size() < 1) {
    setError(string_util::format("Usage: %s", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Player* player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  Npc* targetNpc = dialogueMgr->getTargetNpc();
  if (!targetNpc) {
    setError("Failed to get target npc from dialogue manager");
    return;
  }

  if (!targetNpc->getBody()) {
    setError(string_util::format("Failed to kill [%s], it isn't on the current map", targetNpc->getCharacterProfile().jsonFilePath.c_str()));
    return;
  }

  const bool wasSetToKill = targetNpc->isSetToKill();
  if (!wasSetToKill) {
    // Not a hit, so there's neither a damage number nor a hit fx.
    targetNpc->die(player);
    player->addExp(targetNpc->getCharacterProfile().exp);
    player->updateKillTargetObjectives(targetNpc);
  }
  setSuccess();
}

void CommandHandler::interact(const vector<string>& args) {
  if (args.size() > 2) {
    setError(string_util::format("Usage: %s [npcJsonFilePath]", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Player* player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player.");
    return;
  }

  if (args.size() < 2) {
    const list<Interactable*>& interactables = player->getInRangeInteractables();
    if (interactables.empty()) {
      setError("Failed to interact with nearby interactable objects since there aren't any.");
      return;
    }
    for (auto interactable : interactables) {
      player->interact(interactable);
    }
    setSuccess();
    return;
  }

  const fs::path target{args[1]};

  for (const auto& member : player->getParty()->getMembers()) {
    auto npc = dynamic_pointer_cast<Npc>(member);
    if (!npc) {
      continue;
    }
    if (npc->getCharacterProfile().jsonFilePath != target) {
      continue;
    }
    if (!npc->getBody()) {
      setError(string_util::format("Failed to interact with [%s], it isn't on the current map", target.c_str()));
      return;
    }
    player->interact(npc.get());
    setSuccess();
    return;
  }

  for (const auto& actor : gmMgr->getGameMap()->getDynamicActors()) {
    auto npc = dynamic_pointer_cast<Npc>(actor);
    if (!npc) {
      continue;
    }
    if (npc->getCharacterProfile().jsonFilePath != target) {
      continue;
    }
    if (!npc->getBody()) {
      setError(string_util::format("Failed to interact with [%s], it isn't on the current map", target.c_str()));
      return;
    }
    player->interact(npc.get());
    setSuccess();
    return;
  }

  setError(string_util::format("Failed to make player interact with target [%s], not found", target.c_str()));
}

void CommandHandler::narrate(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <narratives...>", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  dialogueMgr->setTargetNpc(nullptr);
  for (size_t i = 1; i < args.size(); i++) {
    dialogueMgr->getSubtitles()->addSubtitle(args[i]);
  }

  dialogueMgr->getSubtitles()->beginSubtitles();
  setSuccess();
}

void CommandHandler::rest(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <innTmxMapFilePath>", args[0].c_str()));
    return;
  }

  auto roomRentalTracker = SceneManager::the().getCurrentScene<GameScene>()->getRoomRentalTracker();
  const string& tmxMapFilePath = args[1];
  if (!roomRentalTracker->hasCheckedIn(tmxMapFilePath)) {
    auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
    notifications->show("You cannot rest here because you haven't rented this room.");
    setError(string_util::format("Failed to rest in [%s], haven't checked in.", tmxMapFilePath.c_str()));
    return;
  }

  if (!SceneManager::the().getCurrentScene<GameScene>()->getRestManager()->restAtInn()) {
    setError("Unable to rest right now.");
    return;
  }
  setSuccess();
}

void CommandHandler::rentRoomCheckIn(const vector<string>& args) {
  if (args.size() < 4) {
    setError(string_util::format("Usage: %s <innTmxMapFilePath> <bedroomKeyJsonFilePath> <gold>", args[0].c_str()));
    return;
  }

  int fee = 0;
  try {
    fee = std::stoi(args[3]);
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, fee: [%s]", args[3].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, fee: [%s]", args[3].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  auto roomRentalTracker = SceneManager::the().getCurrentScene<GameScene>()->getRoomRentalTracker();
  const string& tmxMapFilePath = args[1];
  if (roomRentalTracker->hasCheckedIn(tmxMapFilePath)) {
    VGLOG(LOG_INFO, "Already rented a room in this inn.");
    setSuccess();
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (player->getGoldBalance() < fee) {
    setError("Failed to rent room, since player has insufficient gold.");
    return;
  }

  const string& bedroomKeyJsonFilePath = args[2];
  unique_ptr<Item> bedroomKey = Item::create(bedroomKeyJsonFilePath);
  if (!bedroomKey) {
    setError(string_util::format("No such item: [%s]", bedroomKeyJsonFilePath.c_str()));
    return;
  }

  roomRentalTracker->checkIn(tmxMapFilePath);

  // If there's no fee, then somebody else has rented this room for the player.
  if (fee > 0) {
    auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
    notifications->show("You rented a room.");
  }

  player->addItem(std::move(bedroomKey));
  if (fee > 0) {
    player->removeGold(fee);
  }

  auto inGameTime = SceneManager::the().getCurrentScene<GameScene>()->getInGameTime();
  inGameTime->runAfter(24, 0, 0, string_util::format("%s %s %s", cmd::kRentRoomCheckOut,
                                                                 tmxMapFilePath.c_str(),
                                                                 bedroomKeyJsonFilePath.c_str()));
  setSuccess();
}

void CommandHandler::rentRoomCheckOut(const vector<string>& args) {
  if (args.size() < 3) {
    setError(string_util::format("Usage: %s <innTmxMapFilePath> <bedroomKeyJsonFilePath>", args[0].c_str()));
    return;
  }

  const string& tmxMapFilePath = args[1];
  auto roomRentalTracker = SceneManager::the().getCurrentScene<GameScene>()->getRoomRentalTracker();
  if (!roomRentalTracker->checkOut(tmxMapFilePath)) {
    setError("Failed to check out.");
    return;
  }

  const string& bedroomKeyJsonFilePath = args[2];
  unique_ptr<Item> item = Item::create(bedroomKeyJsonFilePath);
  if (!item) {
    setError(string_util::format("Failed to create item [%s].", bedroomKeyJsonFilePath.c_str()));
    return;
  }
  Key* bedroomKey = dynamic_cast<Key*>(item.get());
  if (!bedroomKey) {
    setError(string_util::format("Failed to cast item [%s] to key.", bedroomKeyJsonFilePath.c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  gmMgr->setOpened(tmxMapFilePath,
                   GameMap::OpenableObjectType::PORTAL,
                   bedroomKey->getKeyProfile().targetPortalId,
                   false);

  // The door may be in the current map.
  const auto& portals = gmMgr->getGameMap()->getPortals();
  const int portalId = bedroomKey->getKeyProfile().targetPortalId;
  if (gmMgr->getGameMap()->getTmxTiledMapFilePath() == tmxMapFilePath &&
      portalId >= 0 && portalId < static_cast<int>(portals.size())) {
    portals[portalId]->lock();
  }

  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  player->removeItem(bedroomKey);
  setSuccess();
}

void CommandHandler::beginBossFight(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <bossStageProfileJsonPath>", args[0].c_str()));
    return;
  }

  const rapidjson::Document json = json_util::loadFromFile(args[1]);
  if (!json.IsObject()) {
    setError(string_util::format("Failed to load json [%s]", args[1].c_str()));
    return;
  }

  const string targetNpcJsonFilePath = json_util::extract<string>(json, "targetNpcJsonFilePath", "");
  if (targetNpcJsonFilePath.empty()) {
    setError(string_util::format("Failed to extract targetNpcJsonFilePath from json [%s]", args[1].c_str()));
    return;
  }

  const string bgmFilePath = json_util::extract<string>(json, "bgmFilePath", "");
  if (bgmFilePath.empty()) {
    setError(string_util::format("Failed to extract bgmFilePath from json [%s]", args[1].c_str()));
    return;
  }

  vector<string> execOnBegin;
  vector<string> execOnPlayerKilled;
  vector<string> execOnBossKilled;
  if (!extractExec(json, "onBegin", execOnBegin) ||
      !extractExec(json, "onPlayerKilled", execOnPlayerKilled) ||
      !extractExec(json, "onBossKilled", execOnBossKilled)) {
    setError(string_util::format("Failed to extract the cmds to exec from json [%s]", args[1].c_str()));
    return;
  }

  const bool isGameOverOnPlayerKilled
    = !json.HasMember("onPlayerKilled") || json_util::extract<bool>(json["onPlayerKilled"], "isGameOver", true);

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  if (!gmMgr->getGameMap()->beginBossFight(targetNpcJsonFilePath,
                                           bgmFilePath,
                                           isGameOverOnPlayerKilled,
                                           std::move(execOnBegin),
                                           std::move(execOnPlayerKilled),
                                           std::move(execOnBossKilled))) {
    setError(string_util::format("Failed to begin boss fight, bossStageProfileJsonPath: [%s]", args[1].c_str()));
    return;
  }

  setSuccess();
}

void CommandHandler::setInGameTime(const vector<string>& args) {
  if (args.size() < 4) {
    setError(string_util::format("Usage: %s <hour> <minute> <second> [extraDays]", args[0].c_str()));
    return;
  }

  int hour = 0;
  try {
    hour = std::stoi(args[1]);
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, hour: [%s]", args[1].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, hour: [%s]", args[1].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  int minute = 0;
  try {
    minute = std::stoi(args[2]);
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, minute: [%s]", args[2].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, minute: [%s]", args[2].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  int second = 0;
  try {
    second = std::stoi(args[3]);
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, second: [%s]", args[3].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, second: [%s]", args[3].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  int extraDays = 0;
  if (args.size() > 4) {
    try {
      extraDays = std::stoi(args[4]);
    } catch (...) {
      setError(string_util::format("Invalid argument, extraDays: [%s]", args[4].c_str()));
      return;
    }
    constexpr int kMaxExtraDays = 365;
    if (extraDays < 0 || extraDays > kMaxExtraDays) {
      setError(string_util::format("Out of range, extraDays: [%s]", args[4].c_str()));
      return;
    }
  }

  constexpr int kSecondsPerDay = 24 * 60 * 60;
  auto inGameTime = SceneManager::the().getCurrentScene<GameScene>()->getInGameTime();
  inGameTime->fastForwardTo(hour, minute, second);
  inGameTime->fastForward(extraDays * kSecondsPerDay);
  setSuccess();
}

void CommandHandler::loadGameMap(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <mapAlias> [fadeInSec] [fadeOutSec]", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  const string& mapAlias = args[1];
  const optional<string> tmxMapFilePath = gmMgr->getTmxMapFilePathByMapAlias(mapAlias);
  if (!tmxMapFilePath.has_value()) {
    setError(string_util::format("Failed to load game map, unknown map alias: [%s].", mapAlias.c_str()));
    return;
  }

  float fadeInSec = Shade::kFadeInSec;
  if (args.size() >= 3) {
    try {
      fadeInSec = std::stof(args[2]);
    } catch (const invalid_argument& ex) {
      setError(string_util::format("Invalid argument, fadeInSec: [%s]", args[2].c_str()));
      return;
    } catch (const out_of_range& ex) {
      setError(string_util::format("Out of range, fadeInSec: [%s]", args[2].c_str()));
      return;
    } catch (...) {
      setError("Unknown error");
      return;
    }
  }

  float fadeOutSec = Shade::kFadeOutSec;
  if (args.size() >= 4) {
    try {
      fadeOutSec = std::stof(args[3]);
    } catch (const invalid_argument& ex) {
      setError(string_util::format("Invalid argument, fadeInSec: [%s]", args[3].c_str()));
      return;
    } catch (const out_of_range& ex) {
      setError(string_util::format("Out of range, fadeInSec: [%s]", args[3].c_str()));
      return;
    } catch (...) {
      setError("Unknown error");
      return;
    }
  }

  auto afterLoadingGameMap = [gmMgr](const GameMap* newGameMap) {
    Player* player = gmMgr->getPlayer();
    if (!player) {
      return;
    }

    GameMap::Portal* portal = newGameMap->getPortals()[0].get();
    b2Vec2 newPlayerPos = portal->getBody()->GetPosition();
    player->setPosition(newPlayerPos.x, newPlayerPos.y);

    for (auto ally : player->getAllies()) {
      if (!ally->isWaitingForPartyLeader()) {
        ally->setPosition(newPlayerPos.x, newPlayerPos.y);
      } else if (newGameMap->getTmxTiledMapFilePath() != ally->getParty()->getWaitingMemberLocationInfo(
                 ally->getCharacterProfile().jsonFilePath)->tmxMapFilePath) {
        ally->removeFromMap();
      }
    }
  };

  gmMgr->loadGameMap(*tmxMapFilePath, afterLoadingGameMap, fadeInSec, fadeOutSec);
  setSuccess();
}

void CommandHandler::moveToPos(const vector<string>& args) {
  if (args.size() < 4) {
    setError(string_util::format("Usage: %s <characterJsonFilePath> <x> <y> [cmds...]", args[0].c_str()));
    return;
  }

  float x{0};
  try {
    x = std::stof(args[2]) / kPpm;
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, x: [%s]", args[2].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, x: [%s]", args[2].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  float y{0};
  try {
    y = std::stof(args[3]) / kPpm;
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, y: [%s]", args[3].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, y: [%s]", args[3].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  vector<string> cmds;
  if (args.size() >= 5) {
    for (int i = 4; i < static_cast<int>(args.size()); i++) {
      cmds.push_back(args[i]);
    }
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  const fs::path& target{args[1]};
  for (const auto& member : player->getParty()->getMembers()) {
    if (member->getCharacterProfile().jsonFilePath != target) {
      continue;
    }
    auto npc = dynamic_pointer_cast<Npc>(member);
    if (!npc) {
      continue;
    }
    if (!npc->getBody()) {
      setError(string_util::format("Failed to move [%s], it isn't on the current map", target.c_str()));
      return;
    }
    npc->getNpcController().setMoveDest({x, y}, [this, cmds]() {
      for (const auto& cmd : cmds) {
        handle(cmd, /*showNotification=*/false);
      }
    });
    setSuccess();
    return;
  }

  for (const auto& actor : gmMgr->getGameMap()->getDynamicActors()) {
    auto npc = dynamic_pointer_cast<Npc>(actor);
    if (!npc) {
      continue;
    }
    if (npc->getCharacterProfile().jsonFilePath != target) {
      continue;
    }
    if (!npc->getBody()) {
      setError(string_util::format("Failed to move [%s], it isn't on the current map", target.c_str()));
      return;
    }
    npc->getNpcController().setMoveDest({x, y}, [this, cmds]() {
      for (const auto& cmd : cmds) {
        handle(cmd, /*showNotification=*/false);
      }
    });
    setSuccess();
    return;
  }

  setError(string_util::format("Failed to make npc [%s] move to [%f,%f]",target.c_str(), x, y));
}

void CommandHandler::setPos(const vector<string>& args) {
  if (args.size() < 4) {
    setError(string_util::format("Usage: %s <characterJsonFilePath> <x> <y> [isFacingRight]", args[0].c_str()));
    return;
  }

  float x{0};
  try {
    x = std::stof(args[2]) / kPpm;
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, x: [%s]", args[2].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, x: [%s]", args[2].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  float y{0};
  try {
    y = std::stof(args[3]) / kPpm;
  } catch (const invalid_argument& ex) {
    setError(string_util::format("Invalid argument, y: [%s]", args[3].c_str()));
    return;
  } catch (const out_of_range& ex) {
    setError(string_util::format("Out of range, y: [%s]", args[3].c_str()));
    return;
  } catch (...) {
    setError("Unknown error");
    return;
  }

  optional<bool> isFacingRight;
  if (args.size() == 5) {
    if (args[4] != "true" && args[4] != "false") {
      setError(string_util::format("Invalid argument, isFacingRight: [%s]", args[4].c_str()));
      return;
    }
    isFacingRight = args[4] == "true";
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  const fs::path& target{args[1]};
  if (target == "player") {
    if (!player->getBody()) {
      setError(string_util::format("Failed to set position of [%s], it isn't on the current map", target.c_str()));
      return;
    }
    player->setPosition(x, y);
    if (isFacingRight.has_value()) {
      player->setFacingRight(isFacingRight.value());
    }
    setSuccess();
    return;
  }

  for (const auto& member : player->getParty()->getMembers()) {
    if (member->getCharacterProfile().jsonFilePath != target) {
      continue;
    }
    if (!member->getBody()) {
      setError(string_util::format("Failed to set position of [%s], it isn't on the current map", target.c_str()));
      return;
    }
    member->setPosition(x, y);
    if (isFacingRight.has_value()) {
      member->setFacingRight(isFacingRight.value());
    }
    setSuccess();
    return;
  }

  for (const auto& actor : gmMgr->getGameMap()->getDynamicActors()) {
    auto npc = dynamic_pointer_cast<Npc>(actor);
    if (!npc) {
      continue;
    }
    if (npc->getCharacterProfile().jsonFilePath != target) {
      continue;
    }
    if (!npc->getBody()) {
      setError(string_util::format("Failed to set position of [%s], it isn't on the current map", target.c_str()));
      return;
    }
    npc->setPosition(x, y);
    if (isFacingRight.has_value()) {
      npc->setFacingRight(isFacingRight.value());
    }
    setSuccess();
    return;
  }

  setError(string_util::format("Failed to set position of target [%s], not found", target.c_str()));
}

void CommandHandler::retainBodyIfKilled(const vector<string>& args) {
  if (args.size() < 3) {
    setError(string_util::format("Usage: %s <characterJsonProfilePath> <value>", args[0].c_str()));
    return;
  }

  if (args[2] != "true" && args[2] != "false") {
    setError(string_util::format("Invalid argument, value: [%s]", args[2].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  const string target{args[1]};
  const bool value = args[2] == "true";
  if (target == "player") {
    player->setRetainBodyIfKilled(value);
    setSuccess();
    return;
  }

  for (const auto& member : player->getParty()->getMembers()) {
    if (member->getCharacterProfile().jsonFilePath != target) {
      continue;
    }
    member->setRetainBodyIfKilled(value);
    setSuccess();
    return;
  }

  for (const auto& actor : gmMgr->getGameMap()->getDynamicActors()) {
    auto npc = dynamic_pointer_cast<Npc>(actor);
    if (!npc) {
      continue;
    }
    if (npc->getCharacterProfile().jsonFilePath != target) {
      continue;
    }
    npc->setRetainBodyIfKilled(value);
    setSuccess();
    return;
  }

  setError(string_util::format("Failed to setRetainBodyIfKilled for target [%s], not found",
                               target.c_str()));
}

void CommandHandler::resurrect(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <characterJsonProfilePath>", args[0].c_str()));
    return;
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  const string target{args[1]};
  if (target == "player") {
    player->resurrect();
    SceneManager::the().getCurrentScene<GameScene>()->getHud()->updateStatusBars();
    setSuccess();
    return;
  }

  for (const auto& member : player->getParty()->getMembers()) {
    if (member->getCharacterProfile().jsonFilePath != target) {
      continue;
    }
    member->resurrect();
    setSuccess();
    return;
  }

  for (const auto& actor : gmMgr->getGameMap()->getDynamicActors()) {
    auto npc = dynamic_pointer_cast<Npc>(actor);
    if (!npc) {
      continue;
    }
    if (npc->getCharacterProfile().jsonFilePath != target) {
      continue;
    }
    npc->resurrect();
    setSuccess();
    return;
  }

  setError(string_util::format("Failed to resurrect target [%s], not found", target.c_str()));
}

void CommandHandler::setFlag(const vector<string>& args) {
  if (args.size() != 3) {
    setError(string_util::format("Usage: %s <flag> <value>", args[0].c_str()));
    return;
  }

  const optional<int> value = StoryFlags::parseInt(args[2]);
  if (!StoryFlags::isValidName(args[1]) || !value.has_value()) {
    setError(string_util::format("Invalid argument, flag: [%s], value: [%s]", args[1].c_str(), args[2].c_str()));
    return;
  }

  if (StoryFlags::isVirtualName(args[1])) {
    setError(string_util::format("[%s] is computed by the game, so it can't be set", args[1].c_str()));
    return;
  }

  SceneManager::the().getCurrentScene<GameScene>()->getStoryFlags()->set(args[1], *value);
  setSuccess();
}

void CommandHandler::addFlag(const vector<string>& args) {
  if (args.size() != 3) {
    setError(string_util::format("Usage: %s <flag> <delta>", args[0].c_str()));
    return;
  }

  const optional<int> delta = StoryFlags::parseInt(args[2]);
  if (!StoryFlags::isValidName(args[1]) || !delta.has_value()) {
    setError(string_util::format("Invalid argument, flag: [%s], delta: [%s]", args[1].c_str(), args[2].c_str()));
    return;
  }

  if (StoryFlags::isVirtualName(args[1])) {
    setError(string_util::format("[%s] is computed by the game, so it can't be set", args[1].c_str()));
    return;
  }

  SceneManager::the().getCurrentScene<GameScene>()->getStoryFlags()->add(args[1], *delta);
  setSuccess();
}

void CommandHandler::checkFlag(const vector<string>& args) {
  if (args.size() < 2) {
    setError(string_util::format("Usage: %s <condition>", args[0].c_str()));
    return;
  }

  string condition = args[1];
  for (size_t i = 2; i < args.size(); i++) {
    condition += " " + args[i];
  }

  const optional<bool> result
    = SceneManager::the().getCurrentScene<GameScene>()->getStoryFlags()->tryEvaluate(condition);
  if (!result.has_value()) {
    setError(string_util::format("Malformed condition: [%s]", condition.c_str()));
    return;
  }
  if (!*result) {
    setCheckFailed(string_util::format("[%s] is false", condition.c_str()));
    return;
  }
  setSuccess();
}

void CommandHandler::markDaily(const vector<string>& args) {
  if (args.size() != 2) {
    setError(string_util::format("Usage: %s <key>", args[0].c_str()));
    return;
  }

  if (!StoryFlags::isValidName(args[1])) {
    setError(string_util::format("Invalid argument, key: [%s]", args[1].c_str()));
    return;
  }

  SceneManager::the().getCurrentScene<GameScene>()->getFriendship()->markDaily(args[1]);
  setSuccess();
}

void CommandHandler::addFriendship(const vector<string>& args) {
  if (args.size() != 3) {
    setError(string_util::format("Usage: %s <villagerId> <points>", args[0].c_str()));
    return;
  }

  const optional<int> points = StoryFlags::parseInt(args[2]);
  if (!points.has_value() || *points <= 0) {
    setError(string_util::format("Invalid argument, points: [%s] has to be at least 1", args[2].c_str()));
    return;
  }

  if (!SceneManager::the().getCurrentScene<GameScene>()->getFriendship()->addPoints(args[1], *points)) {
    setError(string_util::format("No such villager: [%s]", args[1].c_str()));
    return;
  }
  setSuccess();
}

void CommandHandler::homeBed(const vector<string>& args) {
  if (args.size() > 1) {
    setError(string_util::format("Usage: %s", args[0].c_str()));
    return;
  }

  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  if (!scene->getHomeDecor()->isAtHome()) {
    setError("The player isn't at home.");
    return;
  }

  auto sleep = [](const bool shouldSave) {
    auto scene = SceneManager::the().getCurrentScene<GameScene>();
    if (!scene->getRestManager()->sleepAtHome(shouldSave)) {
      scene->getNotifications()->show("You can't sleep right now.");
    }
  };

  vector<ChoiceWindow::Choice> choices{
      {"Sleep", [sleep]() { sleep(/*shouldSave=*/false); }},
      {"Sleep and save", [sleep]() { sleep(/*shouldSave=*/true); }},
  };
  if (scene->getRestManager()->isBeforeEvening()) {
    choices.push_back({"Rest until evening", []() {
      auto scene = SceneManager::the().getCurrentScene<GameScene>();
      if (!scene->getRestManager()->restUntilEvening()) {
        scene->getNotifications()->show("You can't rest right now.");
      }
    }});
  }
  choices.push_back({"Leave"});

  scene->getWindowManager()->push(std::make_unique<ChoiceWindow>("Bed", std::move(choices)));
  setSuccess();
}

void CommandHandler::homeStorage(const vector<string>& args) {
  if (args.size() > 1) {
    setError(string_util::format("Usage: %s", args[0].c_str()));
    return;
  }

  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  Player* player = scene->getGameMapManager()->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  if (!scene->getHomeDecor()->isAtHome()) {
    setError("The player isn't at home.");
    return;
  }

  // There's nothing to take from an empty chest, so show the player's own items first.
  HomeStorage* storage = scene->getHomeStorage();
  auto window = std::make_unique<TradeWindow>(/*buyer=*/player, /*seller=*/storage, TradeWindow::Mode::STORAGE);
  if (storage->isEmpty()) {
    window->toggleBuySell();
  }
  scene->getWindowManager()->push(std::move(window));
  setSuccess();
}

void CommandHandler::cook(const vector<string>& args) {
  if (args.size() > 1) {
    setError(string_util::format("Usage: %s", args[0].c_str()));
    return;
  }

  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  if (!scene->getGameMapManager()->getPlayer()) {
    setError("Failed to get player");
    return;
  }

  if (!scene->getHomeDecor()->isAtHome()) {
    setError("The player isn't at home.");
    return;
  }

  scene->getWindowManager()->push(std::make_unique<CookingWindow>());
  setSuccess();
}

void CommandHandler::homeMusic(const vector<string>& args) {
  if (args.size() > 1) {
    setError(string_util::format("Usage: %s", args[0].c_str()));
    return;
  }

  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  if (!scene->getHomeDecor()->isAtHome()) {
    setError("The player isn't at home.");
    return;
  }

  scene->getNotifications()->show("Music: " + scene->getHomeMusic()->playNext());
  setSuccess();
}

void CommandHandler::goHome(const vector<string>& args) {
  if (args.size() > 1) {
    setError(string_util::format("Usage: %s", args[0].c_str()));
    return;
  }

  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  auto gmMgr = scene->getGameMapManager();
  Player* player = gmMgr->getPlayer();
  if (!player) {
    setError("Failed to get player");
    return;
  }

  const bool isPlayerBusy = gmMgr->getGameMap()->isInBossFight() ||
                            gmMgr->isLoadingGameMap() ||
                            scene->getShade()->getImageView()->getNumberOfRunningActions() > 0 ||
                            scene->getRestManager()->isResting() ||
                            scene->getDialogueManager()->getSubtitles()->isOngoing() ||
                            player->isSetToKill();
  const bool hasHome = scene->getStoryFlags()->get("home_owned") && scene->getStoryFlags()->get("home_entered");
  if (isPlayerBusy || !hasHome || scene->getHomeDecor()->isAtHome()) {
    scene->getNotifications()->show("The bell stays silent here.");
    setCheckFailed("The player can't go home right now.");
    return;
  }

  // On success, this also brings along everybody who is following the player.
  loadGameMap({cmd::kLoadGameMap, kHomeMapAlias});
  if (_success) {
    scene->getNotifications()->show("The bell rings. You are home.");
  }
}

}  // namespace requiem
