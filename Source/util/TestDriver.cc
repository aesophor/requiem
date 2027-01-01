// Copyright (c) 2018-2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "TestDriver.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <system_error>
#include <unordered_map>

#include <rapidjson/document.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <objc/message.h>
#include <objc/runtime.h>
#endif

#include "Constants.h"
#include "Audio.h"
#include "character/Npc.h"
#include "character/Player.h"
#include "input/InputManager.h"
#include "item/Item.h"
#include "scene/GameScene.h"
#include "scene/MainMenuScene.h"
#include "scene/SceneManager.h"
#include "ui/ChoiceWindow.h"
#include "ui/gift/GiftWindow.h"
#include "ui/pause_menu/villagers/VillagerListView.h"
#include "ui/cooking/CookingWindow.h"
#include "util/Logger.h"
#include "util/StringUtil.h"

namespace fs = std::filesystem;
using namespace std;
USING_NS_AX;

namespace requiem {

namespace {

using KeyCode = EventKeyboard::KeyCode;

constexpr char kTestDirEnvVar[] = "REQUIEM_TEST_DIR";
constexpr char kTestShowEnvVar[] = "REQUIEM_TEST_SHOW";
constexpr char kCmdFile[] = "cmd.txt";
constexpr char kDoneFile[] = "done.txt";
constexpr float kTapDuration = .1f;
constexpr float kTapGap = .05f;
constexpr float kShotTimeout = 15.0f;
constexpr float kTickDelta = 1.0f / kFps;
constexpr int kMaxSpeed = 20;

const unordered_map<string, KeyCode> kKeys = {
  {"UP", KeyCode::KEY_UP_ARROW},
  {"DOWN", KeyCode::KEY_DOWN_ARROW},
  {"LEFT", KeyCode::KEY_LEFT_ARROW},
  {"RIGHT", KeyCode::KEY_RIGHT_ARROW},
  {"ENTER", KeyCode::KEY_ENTER},
  {"RETURN", KeyCode::KEY_ENTER},
  {"ESC", KeyCode::KEY_ESCAPE},
  {"ESCAPE", KeyCode::KEY_ESCAPE},
  {"SPACE", KeyCode::KEY_SPACE},
  {"TAB", KeyCode::KEY_TAB},
  {"BACKSPACE", KeyCode::KEY_BACKSPACE},
  {"DELETE", KeyCode::KEY_DELETE},
  {"SHIFT", KeyCode::KEY_LEFT_SHIFT},
  {"RSHIFT", KeyCode::KEY_RIGHT_SHIFT},
  {"CTRL", KeyCode::KEY_LEFT_CTRL},
  {"RCTRL", KeyCode::KEY_RIGHT_CTRL},
  {"ALT", KeyCode::KEY_LEFT_ALT},
  {"RALT", KeyCode::KEY_RIGHT_ALT},
  {"CAPSLOCK", KeyCode::KEY_CAPS_LOCK},
  {"GRAVE", KeyCode::KEY_GRAVE},
  {"MINUS", KeyCode::KEY_MINUS},
  {"EQUAL", KeyCode::KEY_EQUAL},
  {"COMMA", KeyCode::KEY_COMMA},
  {"PERIOD", KeyCode::KEY_PERIOD},
  {"SLASH", KeyCode::KEY_SLASH},
  {"SEMICOLON", KeyCode::KEY_SEMICOLON},
  {"LBRACKET", KeyCode::KEY_LEFT_BRACKET},
  {"RBRACKET", KeyCode::KEY_RIGHT_BRACKET},
};

optional<KeyCode> parseKey(string name) {
  string_util::toUpper(name);
  if (name.size() == 1 && name[0] >= 'A' && name[0] <= 'Z') {
    return static_cast<KeyCode>(static_cast<int>(KeyCode::KEY_A) + (name[0] - 'A'));
  }
  if (name.size() == 1 && name[0] >= '0' && name[0] <= '9') {
    return static_cast<KeyCode>(static_cast<int>(KeyCode::KEY_0) + (name[0] - '0'));
  }
  const auto it = kKeys.find(name);
  return it != kKeys.end() ? optional<KeyCode>{it->second} : nullopt;
}

optional<float> parseSeconds(const string& s) {
  char* end = nullptr;
  const float value = strtof(s.c_str(), &end);
  return (!s.empty() && *end == '\0' && isfinite(value) && value >= 0) ? optional<float>{value} : nullopt;
}

// The same event as the one which the window sends for a real key.
void dispatchKey(const KeyCode keyCode, const bool isPressed) {
  EventKeyboard event{keyCode, isPressed};
  Director::getInstance()->getEventDispatcher()->dispatchEvent(&event);
}

GameScene* getGameScene() {
  return SceneManager::the().getCurrentScene<GameScene>();
}

// Whether a map has been loaded and its fade-in has finished.
bool isMapReady(const GameScene* scene) {
  return scene && scene->getGameMapManager()->getGameMap() &&
         !scene->getGameMapManager()->isLoadingGameMap() &&
         scene->getShade()->getImageView()->getNumberOfRunningActions() == 0;
}

bool isDialogueMenuVisible(const GameScene* scene) {
  return scene->getDialogueManager()->getDialogueMenu()->getLayer()->isVisible();
}

bool isDialogueOngoing(const GameScene* scene) {
  return scene->getDialogueManager()->getSubtitles()->isOngoing() || isDialogueMenuVisible(scene);
}

vector<string> getDialogueOptions(const GameScene* scene) {
  vector<string> options;
  if (isDialogueMenuVisible(scene)) {
    for (const auto dialogue : scene->getDialogueManager()->getDialogueMenu()->getDialogueListView()->getObjects()) {
      options.push_back(dialogue && !dialogue->getLines().empty() ? dialogue->getLines().front() : "");
    }
  }
  return options;
}

// macOS slows down an app whose window isn't visible.
void disableAppNap() {
#ifdef __APPLE__
  constexpr uint64_t kUserInitiated = 0x00FFFFFFULL;
  constexpr uint64_t kLatencyCritical = 0xFF00000000ULL;
  const auto processInfoClass = reinterpret_cast<id>(objc_getClass("NSProcessInfo"));
  if (!processInfoClass) {
    return;
  }
  const id processInfo = reinterpret_cast<id (*)(id, SEL)>(objc_msgSend)(
      processInfoClass, sel_registerName("processInfo"));
  const id activity = reinterpret_cast<id (*)(id, SEL, uint64_t, CFStringRef)>(objc_msgSend)(
      processInfo, sel_registerName("beginActivityWithOptions:reason:"),
      kUserInitiated | kLatencyCritical, CFSTR("play-testing"));
  if (activity) {
    CFRetain(reinterpret_cast<CFTypeRef>(activity));  // never ends
  }
#endif
}

bool isRequested() {
  const char* dir = getenv(kTestDirEnvVar);
  return dir && *dir;
}

#if (AX_TARGET_PLATFORM == AX_PLATFORM_MAC)
constexpr long kActivationPolicyAccessory = 1;  // no Dock icon, no menu bar
constexpr unsigned long kOcclusionStateVisible = 1UL << 1;
constexpr int kMinTopMargin = 40;  // the menu bar

template <typename Ret, typename... Args>
Ret sendMsg(const id receiver, const char* selector, const Args... args) {
  return reinterpret_cast<Ret (*)(id, SEL, Args...)>(objc_msgSend)(
      receiver, sel_registerName(selector), args...);
}

id getSharedApp() {
  return sendMsg<id>(reinterpret_cast<id>(objc_getClass("NSApplication")), "sharedApplication");
}

GLViewImpl* getGLView() {
  return static_cast<GLViewImpl*>(Director::getInstance()->getGLView());
}

// In points, the origin is the top left corner of the main screen (same as in GLFW).
optional<CGRect> getBuiltinScreen() {
  array<CGDirectDisplayID, 16> displays{};
  uint32_t count = 0;
  if (CGGetActiveDisplayList(displays.size(), displays.data(), &count) != kCGErrorSuccess) {
    return nullopt;
  }
  for (uint32_t i = 0; i < count; i++) {
    if (CGDisplayIsBuiltin(displays[i])) {
      return CGDisplayBounds(displays[i]);
    }
  }
  return nullopt;
}

// The top left corner of a window of the given size in the middle of the built-in screen.
optional<pair<int, int>> getTestWindowPos(const ax::Size& size) {
  const auto screen = getBuiltinScreen();
  if (!screen) {
    return nullopt;
  }
  const int left = max(0, static_cast<int>((screen->size.width - size.width) / 2));
  const int top = max(kMinTopMargin, static_cast<int>((screen->size.height - size.height) / 2));
  return pair{static_cast<int>(screen->origin.x) + left, static_cast<int>(screen->origin.y) + top};
}

// Returns whether the window had to be moved.
bool moveToTestWindowPos() {
  GLFWwindow* window = getGLView()->getWindow();
  int x = 0, y = 0, w = 0, h = 0;
  glfwGetWindowPos(window, &x, &y);
  glfwGetWindowSize(window, &w, &h);

  const auto pos = getTestWindowPos({static_cast<float>(w), static_cast<float>(h)});
  if (!pos || *pos == pair{x, y}) {
    return false;
  }
  glfwSetWindowPos(window, pos->first, pos->second);
  return true;
}

string describeWindow() {
  GLFWwindow* window = getGLView()->getWindow();
  const id app = getSharedApp();
  const id nsWindow = static_cast<id>(getGLView()->getCocoaWindow());

  int x = 0, y = 0, w = 0, h = 0;
  glfwGetWindowPos(window, &x, &y);
  glfwGetWindowSize(window, &w, &h);

  const auto screen = getBuiltinScreen();
  const bool isOnBuiltinScreen = screen && CGRectContainsRect(*screen, CGRectMake(x, y, w, h));

  ostringstream oss;
  oss << "x=" << x << " y=" << y << " w=" << w << " h=" << h
      << " onBuiltinScreen=" << isOnBuiltinScreen
      << " shown=" << glfwGetWindowAttrib(window, GLFW_VISIBLE)
      << " focused=" << glfwGetWindowAttrib(window, GLFW_FOCUSED)
      << " covered=" << !(sendMsg<unsigned long>(nsWindow, "occlusionState") & kOcclusionStateVisible)
      << " appActive=" << sendMsg<bool>(app, "isActive")
      << " activationPolicy=" << sendMsg<long>(app, "activationPolicy");
  return oss.str();
}
#endif

// Builds the JSON snapshot for the `dump` line.
class Snapshot final {
 public:
  string build() {
    _json.SetObject();

    const auto scene = getGameScene();
    if (scene) {
      addMember(_json, "scene", str("GameScene"));
      addGameScene(*scene);
    } else {
      const bool isMainMenu = SceneManager::the().getCurrentScene<MainMenuScene>() != nullptr;
      addMember(_json, "scene", str(isMainMenu ? "MainMenuScene" : "unknown"));
    }

    addMember(_json, "framesDrawn", Value(Director::getInstance()->getTotalFrames()));

    rapidjson::Value labels(rapidjson::kArrayType);
    addVisibleLabels(SceneManager::the().getCurrentScene(), labels);
    addMember(_json, "visibleText", std::move(labels));

    rapidjson::StringBuffer buffer;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
    writer.SetIndent(' ', 1);
    _json.Accept(writer);
    return buffer.GetString();
  }

 private:
  using Value = rapidjson::Value;

  Value str(const string_view s) {
    return Value(s.data(), static_cast<rapidjson::SizeType>(s.size()), _json.GetAllocator());
  }

  Value num(const float f) const {
    return Value(isfinite(f) ? round(f * 100.0) / 100.0 : 0.0);  // NaN isn't valid in JSON.
  }

  void addMember(Value& obj, const char* key, Value&& value) {
    obj.AddMember(Value(key, _json.GetAllocator()), value, _json.GetAllocator());
  }

  void append(Value& arr, Value&& value) {
    arr.PushBack(value, _json.GetAllocator());
  }

  void addPos(Value& obj, const b2Body* body) {
    if (!body) {
      return;
    }
    addMember(obj, "x", num(body->GetPosition().x * kPpm));
    addMember(obj, "y", num(body->GetPosition().y * kPpm));
  }

  void addGameScene(const GameScene& scene) {
    const auto gmMgr = scene.getGameMapManager();
    const auto gameMap = gmMgr->getGameMap();
    const auto player = gmMgr->getPlayer();

    Value map(rapidjson::kObjectType);
    addMember(map, "isLoading", Value(!isMapReady(&scene)));
    if (gameMap) {
      addMember(map, "file", str(gameMap->getTmxTiledMapFilePath()));
      addMember(map, "location", str(gameMap->getLocationName()));
      addMember(map, "width", num(gameMap->getWidth()));
      addMember(map, "height", num(gameMap->getHeight()));
      addMember(map, "isInBossFight", Value(gameMap->isInBossFight()));
    }
    addMember(_json, "map", std::move(map));
    addMember(_json, "bgm", str(Audio::the().getBgmFilePath().native()));
    addMember(_json, "homeMusic", str(scene.getHomeMusic()->getTrackId()));

    Value time(rapidjson::kObjectType);
    addMember(time, "day", Value(scene.getInGameTime()->getDay()));
    addMember(time, "hour", Value(scene.getInGameTime()->getHour()));
    addMember(time, "minute", Value(scene.getInGameTime()->getMinute()));
    addMember(time, "secondsElapsed", Value(scene.getInGameTime()->getSecondsElapsed()));
    addMember(_json, "inGameTime", std::move(time));

    Value flags(rapidjson::kObjectType);
    for (const auto& [name, value] : scene.getStoryFlags()->getAll()) {
      addMember(flags, name.c_str(), Value(value));
    }
    addMember(_json, "storyFlags", std::move(flags));
    addFriendship(*scene.getFriendship());

    addDialogue(scene);
    addMenus(scene);
    addMember(_json, "isResting", Value(scene.getRestManager()->isResting()));

    Value homeStorage(rapidjson::kObjectType);
    for (const auto& [itemJsonFilePath, amount] : scene.getHomeStorage()->getItemAmounts()) {
      addMember(homeStorage, itemJsonFilePath.c_str(), Value(amount));
    }
    addMember(_json, "homeStorage", std::move(homeStorage));
    addHomeDecor(*scene.getHomeDecor());
    if (player) {
      addPlayer(*player);
    }
    if (gameMap) {
      addMapContents(*gameMap);
    }
  }

  void addFriendship(const Friendship& friendship) {
    Value villagers(rapidjson::kObjectType);
    for (const auto& villager : friendship.getVillagers()) {
      Value obj(rapidjson::kObjectType);
      addMember(obj, "hasMet", Value(friendship.hasMet(villager.id)));
      addMember(obj, "points", Value(friendship.getPoints(villager.id)));
      addMember(obj, "hearts", Value(friendship.getHearts(villager.id)));
      addMember(obj, "hasTalkedToday", Value(friendship.hasTalkedToday(villager.id)));
      addMember(obj, "hasGiftedToday", Value(friendship.hasGiftedToday(villager.id)));
      addMember(obj, "page", str(VillagerListView::generateDesc(villager)));  // includes the known tastes
      addMember(villagers, villager.id.c_str(), std::move(obj));
    }

    Value marks(rapidjson::kArrayType);
    for (const auto& key : friendship.getTodaysMarks()) {
      append(marks, str(key));
    }

    Value obj(rapidjson::kObjectType);
    addMember(obj, "villagers", std::move(villagers));
    addMember(obj, "todaysMarks", std::move(marks));
    addMember(_json, "friendship", std::move(obj));
  }

  Value serializePiece(const HomeDecor::Piece& piece) {
    Value obj(rapidjson::kObjectType);
    addMember(obj, "item", str(piece.itemJsonFilePath));
    addMember(obj, "x", num(piece.x));
    addMember(obj, "y", num(piece.y));
    addMember(obj, "isFlipped", Value(piece.isFlipped));
    return obj;
  }

  void addHomeDecor(const HomeDecor& homeDecor) {
    Value obj(rapidjson::kObjectType);
    addMember(obj, "isInitialized", Value(homeDecor.isInitialized()));
    addMember(obj, "isDecorating", Value(homeDecor.isDecorating()));
    addMember(obj, "state", str(homeDecor.getState() == HomeDecor::State::SELECTING ? "selecting" :
                                homeDecor.getState() == HomeDecor::State::HOLDING ? "holding" : "none"));
    if (const auto piece = homeDecor.getCurrentPiece()) {
      addMember(obj, "currentPiece", serializePiece(*piece));
      addMember(obj, "isCurrentPieceNew", Value(homeDecor.isCurrentPieceNew()));
      addMember(obj, "isCurrentPieceValid", Value(homeDecor.isCurrentPieceValid()));
    }

    Value pieces(rapidjson::kArrayType);
    for (const auto& piece : homeDecor.getPieces()) {
      append(pieces, serializePiece(piece));
    }
    addMember(obj, "pieces", std::move(pieces));
    addMember(_json, "homeDecor", std::move(obj));
  }

  void addDialogue(const GameScene& scene) {
    const auto dialogueMgr = scene.getDialogueManager();
    const auto npc = dialogueMgr->getTargetNpc();

    Value dialogue(rapidjson::kObjectType);
    addMember(dialogue, "isOngoing", Value(isDialogueOngoing(&scene)));
    addMember(dialogue, "text", str(dialogueMgr->getSubtitles()->getCurrentText()));
    addMember(dialogue, "npc", str(npc ? npc->getCharacterProfile().jsonFilePath.native() : ""));

    Value options(rapidjson::kArrayType);
    for (const auto& option : getDialogueOptions(&scene)) {
      append(options, str(option));
    }
    addMember(dialogue, "options", std::move(options));
    if (isDialogueMenuVisible(&scene)) {
      const auto selected = dialogueMgr->getDialogueMenu()->getDialogueListView()->getSelectedObject();
      addMember(dialogue, "selectedOption",
                str(selected && !selected->getLines().empty() ? selected->getLines().front() : ""));
    }
    if (npc && !npc->getDialogueTree().isEmpty()) {
      Value greeting(rapidjson::kArrayType);
      for (const auto& line : npc->getDialogueTree().getGreetingLines()) {
        append(greeting, str(line));
      }
      addMember(dialogue, "greeting", std::move(greeting));  // the one for the current time
    }
    addMember(_json, "dialogue", std::move(dialogue));
  }

  void addMenus(const GameScene& scene) {
    Value menus(rapidjson::kObjectType);
    const auto pauseMenu = scene.getPauseMenu();
    addMember(menus, "pauseMenu", str(pauseMenu->isVisible() ? PauseMenu::_kPaneNames[pauseMenu->getCurrentPaneIdx()] : ""));
    addMember(menus, "isPauseMenuDialogOpen", Value(pauseMenu->isVisible() && pauseMenu->getDialog()->isVisible()));
    addMember(menus, "isConsoleOpen", Value(scene.getConsole()->isVisible()));
    addMember(menus, "windowCount", Value(scene.getWindowManager()->getSize()));
    const auto window = scene.getWindowManager()->top();
    addMember(menus, "topWindow", str(window ? window->getTitle() : ""));
    if (const auto choiceWindow = dynamic_cast<const ChoiceWindow*>(window)) {
      Value choices(rapidjson::kArrayType);
      for (const auto& choice : choiceWindow->getChoices()) {
        append(choices, str(choice.text));
      }
      addMember(menus, "choices", std::move(choices));
      const auto selected = choiceWindow->getSelectedChoice();
      addMember(menus, "selectedChoice", str(selected ? selected->text : ""));
    }
    if (const auto cookingWindow = dynamic_cast<const CookingWindow*>(window)) {
      const auto selected = cookingWindow->getSelectedRecipe();
      Value cooking(rapidjson::kObjectType);
      addMember(cooking, "recipes", serializeRecipes(cookingWindow->getCookbook().getKnownRecipes()));
      addMember(cooking, "selected", str(selected ? selected->id : ""));
      addMember(menus, "cooking", std::move(cooking));
    }
    if (const auto giftWindow = dynamic_cast<const GiftWindow*>(window)) {
      Value gifts(rapidjson::kArrayType);
      for (const auto item : giftWindow->getItems()) {
        append(gifts, str(item->getItemProfile().jsonFilePath.native()));
      }
      addMember(menus, "gifts", std::move(gifts));
      const auto selected = giftWindow->getSelectedItem();
      addMember(menus, "selectedGift", str(selected ? selected->getItemProfile().jsonFilePath.native() : ""));
    }
    addMember(_json, "menus", std::move(menus));
  }

  Value serializeRecipes(const vector<const Cookbook::Recipe*>& recipes) {
    const auto player = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager()->getPlayer();
    Value obj(rapidjson::kObjectType);
    for (const auto recipe : recipes) {
      Value ingredients(rapidjson::kObjectType);
      for (const auto& [item, needed] : recipe->ingredients) {
        const string& itemJson = item->getItemProfile().jsonFilePath.native();
        addMember(ingredients, itemJson.c_str(),
                  str(string_util::format("%d/%d", player ? player->getItemAmount(itemJson) : 0, needed)));
      }
      addMember(obj, recipe->id.c_str(), std::move(ingredients));
    }
    return obj;
  }

  // The base stats are in "player".
  void addMealAndEffectiveStats(const Player& player) {
    const StatBonus bonus = player.getStatBonus();
    Value obj(rapidjson::kObjectType);
    addMember(obj, "strength", Value(player.getStrength()));
    addMember(obj, "dexterity", Value(player.getDexterity()));
    addMember(obj, "intelligence", Value(player.getIntelligence()));
    addMember(obj, "luck", Value(player.getLuck()));
    addMember(obj, "moveSpeed", num(player.getMoveSpeed()));
    addMember(obj, "jumpHeight", num(player.getJumpHeight()));
    addMember(obj, "meleeDamage", Value(player.getMeleeDamage()));
    addMember(obj, "extraMagicDamage", Value(player.getMagicDamage(0)));
    addMember(obj, "criticalHitChance", num(player.getCriticalHitChance()));
    addMember(obj, "defense", Value(player.getDefense()));
    addMember(obj, "bonus", str(bonus.toString()));
    addMember(_json, "effectiveStats", std::move(obj));

    Value meal(rapidjson::kObjectType);
    if (player.getMeal()) {
      addMember(meal, "json", str(player.getMeal()->itemJsonFilePath.native()));
      addMember(meal, "name", str(player.getMeal()->name));
      addMember(meal, "bonus", str(player.getMeal()->bonus.toString()));
    }
    addMember(_json, "meal", std::move(meal));
    addMember(_json, "knownRecipes", serializeRecipes(Cookbook{}.getKnownRecipes()));
  }

  void addPlayer(Player& player) {
    const auto& profile = player.getCharacterProfile();

    Value obj(rapidjson::kObjectType);
    addPos(obj, player.getBody());
    addMember(obj, "facing", str(player.isFacingRight() ? "right" : "left"));
    addMember(obj, "isKilled", Value(player.isKilled()));
    addMember(obj, "isOnGround", Value(player.getBody() && player.isOnGround()));
    addMember(obj, "isCrouching", Value(player.isCrouching()));
    addMember(obj, "level", Value(profile.level));
    addMember(obj, "exp", Value(profile.exp));
    addMember(obj, "health", Value(profile.health));
    addMember(obj, "fullHealth", Value(profile.fullHealth));
    addMember(obj, "stamina", Value(profile.stamina));
    addMember(obj, "fullStamina", Value(profile.fullStamina));
    addMember(obj, "magicka", Value(profile.magicka));
    addMember(obj, "fullMagicka", Value(profile.fullMagicka));
    addMember(obj, "strength", Value(profile.strength));
    addMember(obj, "dexterity", Value(profile.dexterity));
    addMember(obj, "intelligence", Value(profile.intelligence));
    addMember(obj, "luck", Value(profile.luck));
    addMember(obj, "gold", Value(player.getGoldBalance()));
    addMember(obj, "isNearPortal", Value(player.getPortal() != nullptr));
    addMember(obj, "inRangeInteractables", Value(static_cast<int>(player.getInRangeInteractables().size())));
    addMember(obj, "inRangeItems", Value(static_cast<int>(player.getInRangeItems().size())));
    addMember(_json, "player", std::move(obj));
    addMealAndEffectiveStats(player);

    addMember(_json, "inventory", serializeInventory(player));

    // These are in "inventory" too.
    Value furniture(rapidjson::kObjectType);
    for (const auto item : player.getInventory()[Item::Type::FURNITURE]) {
      addMember(furniture, item->getItemProfile().jsonFilePath.c_str(), Value(item->getAmount()));
    }
    addMember(_json, "furniture", std::move(furniture));

    addMember(_json, "equipped", serializeEquipped(player));
    addMember(_json, "look", serializeLook(player));

    Value quests(rapidjson::kObjectType);
    addMember(quests, "inProgress", serializeQuests(player.getQuestBook().getInProgressQuests()));
    addMember(quests, "completed", serializeQuests(player.getQuestBook().getCompletedQuests()));
    addMember(_json, "quests", std::move(quests));

    Value party(rapidjson::kArrayType);
    if (const auto playerParty = player.getParty()) {
      for (const auto& member : playerParty->getMembers()) {
        const string& jsonFilePath = member->getCharacterProfile().jsonFilePath.native();
        Value memberObj(rapidjson::kObjectType);
        addMember(memberObj, "json", str(jsonFilePath));
        addMember(memberObj, "name", str(member->getCharacterProfile().name));
        addMember(memberObj, "health", Value(member->getCharacterProfile().health));
        addMember(memberObj, "isSetToKill", Value(member->isSetToKill()));
        addPos(memberObj, member->getBody());
        if (const auto info = playerParty->getWaitingMemberLocationInfo(jsonFilePath)) {
          addMember(memberObj, "waitingAt", str(info->tmxMapFilePath));
        }
        addMember(memberObj, "inventory", serializeInventory(*member));
        addMember(memberObj, "equipped", serializeEquipped(*member));
        addMember(memberObj, "look", serializeLook(*member));
        append(party, std::move(memberObj));
      }
    }
    addMember(_json, "party", std::move(party));
  }

  Value serializeInventory(const Character& character) {
    Value inventory(rapidjson::kObjectType);
    for (const auto& items : character.getInventory()) {
      for (const auto item : items) {
        addMember(inventory, item->getItemProfile().jsonFilePath.c_str(), Value(item->getAmount()));
      }
    }
    return inventory;
  }

  Value serializeEquipped(const Character& character) {
    Value equipped(rapidjson::kArrayType);
    for (const auto equipment : character.getEquipmentSlots()) {
      if (equipment) {
        append(equipped, str(equipment->getItemProfile().jsonFilePath.native()));
      }
    }
    return equipped;
  }

  // What the body looks like: the layers of its paperdoll from bottom to top, or its own spritesheet.
  Value serializeLook(const Character& character) {
    const auto spritesheet = character.getBodySpritesheet();
    const auto look = character.getLook();

    Value slots(rapidjson::kObjectType);
    for (int type = 0; type < Equipment::Type::SIZE; type++) {
      const auto equipment = character.getEquipmentSlots()[type];
      addMember(slots, Equipment::kEquipmentTypeStr[type].c_str(),
                str(equipment ? equipment->getItemProfile().jsonFilePath.native() : ""));
    }
    Value layers(rapidjson::kArrayType);
    if (look) {
      for (const auto& filePath : look->layers) {
        append(layers, str(filePath.native()));
      }
    }

    // What is really drawn. Characters with the same look share their texture.
    const auto texture = spritesheet ? spritesheet->getTexture() : nullptr;
    const bool isPaperdoll = look && texture == look->texture.get();

    Value obj(rapidjson::kObjectType);
    addMember(obj, "slots", std::move(slots));
    addMember(obj, "layers", std::move(layers));
    addMember(obj, "drawn", str(!texture ? "nothing" : isPaperdoll ? "paperdoll" : "spritesheet"));
    addMember(obj, "texture", str(string_util::format("%p", static_cast<const void*>(texture))));
    return obj;
  }

  Value serializeQuests(const vector<Quest*>& quests) {
    Value arr(rapidjson::kArrayType);
    for (const auto quest : quests) {
      Value obj(rapidjson::kObjectType);
      addMember(obj, "json", str(quest->getQuestProfile().jsonFilePath.native()));
      addMember(obj, "title", str(quest->getQuestProfile().title));
      addMember(obj, "stage", Value(quest->getCurrentStageIdx()));
      if (!quest->isCompleted() && quest->getCurrentStageIdx() >= 0 && quest->getCurrentStage().objective) {
        addMember(obj, "objective", str(quest->getCurrentStage().objective->getDesc()));
      }
      append(arr, std::move(obj));
    }
    return arr;
  }

  void addMapContents(const GameMap& gameMap) {
    Value npcs(rapidjson::kArrayType);
    Value items(rapidjson::kArrayType);
    for (const auto& actor : gameMap.getDynamicActors()) {
      if (const auto npc = dynamic_cast<Npc*>(actor.get())) {
        const auto& profile = npc->getCharacterProfile();
        Value obj(rapidjson::kObjectType);
        addMember(obj, "json", str(profile.jsonFilePath.native()));
        addMember(obj, "name", str(profile.name));
        addPos(obj, npc->getBody());
        addMember(obj, "isEnemy", Value(npc->getDisposition() == Npc::Disposition::ENEMY));
        addMember(obj, "health", Value(profile.health));
        addMember(obj, "isKilled", Value(npc->isKilled()));
        addMember(obj, "isAttacking", Value(npc->isAttacking()));
        addMember(obj, "isVisible", Value(npc->getNode() && npc->getNode()->isVisible()));
        addMember(obj, "isFading", Value(npc->isFading()));
        addMember(obj, "equipped", serializeEquipped(*npc));
        addMember(obj, "look", serializeLook(*npc));
        append(npcs, std::move(obj));
      } else if (const auto item = dynamic_cast<Item*>(actor.get())) {
        Value obj(rapidjson::kObjectType);
        addMember(obj, "json", str(item->getItemProfile().jsonFilePath.native()));
        addMember(obj, "amount", Value(item->getAmount()));
        addPos(obj, item->getBody());
        append(items, std::move(obj));
      }
    }
    addMember(_json, "npcs", std::move(npcs));
    addMember(_json, "itemsOnGround", std::move(items));

    Value portals(rapidjson::kArrayType);
    for (const auto& portal : gameMap.getPortals()) {
      Value obj(rapidjson::kObjectType);
      addMember(obj, "id", Value(static_cast<int>(portals.Size())));
      addMember(obj, "to", str(portal->getDestTmxMapFilePath()));
      addMember(obj, "toPortalId", Value(portal->getDestPortalId()));
      addMember(obj, "isLocked", Value(portal->isLocked()));
      addMember(obj, "entersOnContact", Value(portal->willInteractOnContact()));
      addPos(obj, portal->getBody());
      append(portals, std::move(obj));
    }
    addMember(_json, "portals", std::move(portals));
  }

  // Everything that can be read on the screen, with positions in the 600x300 virtual
  // screen (labels in the map itself, e.g. damage numbers, are in map coordinates).
  void addVisibleLabels(const Node* node, Value& labels) {
    if (!node || !node->isVisible()) {
      return;
    }
    if (const auto label = dynamic_cast<const Label*>(node)) {
      if (!label->getString().empty() && label->getDisplayedOpacity() > 0) {
        const Vec2 pos = label->convertToWorldSpace(Vec2::ZERO);
        const auto& color = label->getTextColor();
        Value obj(rapidjson::kObjectType);
        addMember(obj, "text", str(label->getString()));
        addMember(obj, "x", num(pos.x));
        addMember(obj, "y", num(pos.y));
        addMember(obj, "color", str(string_util::format("#%02x%02x%02x", color.r, color.g, color.b)));
        append(labels, std::move(obj));
      }
      return;
    }
    for (const auto child : node->getChildren()) {
      addVisibleLabels(child, labels);
    }
  }

  rapidjson::Document _json;
};

}  // namespace

TestDriver& TestDriver::the() {
  static TestDriver instance;
  return instance;
}

void TestDriver::prepareWindow([[maybe_unused]] const ax::Size& size) {
#if (AX_TARGET_PLATFORM == AX_PLATFORM_MAC)
  if (!isRequested()) {
    return;
  }

  // Or else macOS would show its crash dialog. SIGSEGV is handled in main().
  for (const int sig : {SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGTRAP}) {
    signal(sig, [](int sig) { _Exit(128 + sig); });
  }

  // GLFW launches the app in glfwInit(), and makes it a regular one if it has a menu bar.
  // Initialize it here first, axmol's own call to glfwInit() will have no effect.
  sendMsg<bool>(getSharedApp(), "setActivationPolicy:", kActivationPolicyAccessory);
  glfwInitHint(GLFW_COCOA_MENUBAR, GLFW_FALSE);
  if (!glfwInit()) {
    VGLOG(LOG_ERR, "Failed to initialize GLFW");
    return;
  }

  glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
  glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
  if (const auto pos = getTestWindowPos(size)) {
    glfwWindowHint(GLFW_POSITION_X, pos->first);
    glfwWindowHint(GLFW_POSITION_Y, pos->second);
  }

  // Stay hidden, see showWindow(). macOS moves windows with a title bar to the main screen.
  GLContextAttrs attrs = GLView::getGLContextAttrs();
  attrs.visible = false;
  attrs.decorated = false;
  GLView::setGLContextAttrs(attrs);
#endif
}

void TestDriver::showWindow() {
#if (AX_TARGET_PLATFORM == AX_PLATFORM_MAC)
  if (!isRequested()) {
    return;
  }

  // By default the window is never put on any screen. The game still draws into it, so
  // everything works as usual, screenshots included.
  const char* show = getenv(kTestShowEnvVar);
  if (!show || string_view{show} != "1") {
    VGLOG(LOG_INFO, "Test window: %s", describeWindow().c_str());
    return;
  }

  const bool wasMovedBefore = moveToTestWindowPos();
  // glfwShowWindow() would put it in front of the other windows.
  sendMsg<void>(static_cast<id>(getGLView()->getCocoaWindow()), "orderBack:", static_cast<id>(nullptr));
  const bool wasMovedAfter = moveToTestWindowPos();
  VGLOG(LOG_INFO, "Test window: %s, corrected while hidden: %d, after showing: %d",
        describeWindow().c_str(), wasMovedBefore, wasMovedAfter);
#endif
}

void TestDriver::startIfRequested() {
  if (!isRequested()) {
    return;
  }

  error_code ec;
  _dir = fs::absolute(getenv(kTestDirEnvVar), ec);
  VGLOG(LOG_INFO, "Test driver is on, dir: [%s], cwd: [%s]", _dir.c_str(), fs::current_path(ec).c_str());

  disableAppNap();
  Director::getInstance()->getEventDispatcher()->addCustomEventListener(
      Director::EVENT_AFTER_UPDATE, [this](EventCustom*) { onAfterUpdate(); });
}

void TestDriver::onAfterUpdate() {
  const auto director = Director::getInstance();
  tick(director->getDeltaTime());

  // The physics advances by a fixed step per tick, so scaling the time alone would
  // pull it apart from the timers. Run more ticks per frame instead.
  for (int i = 1; i < _speed; i++) {
    // The director switches to the new scene at the end of this frame.
    if (_isQuitting || director->getRunningScene() != SceneManager::the().getCurrentScene()) {
      return;
    }
    // Changing the map frees what this frame is about to draw, so don't rush through that.
    const auto scene = getGameScene();
    if (scene && (scene->getGameMapManager()->isLoadingGameMap() ||
                  scene->getShade()->getImageView()->getNumberOfRunningActions() > 0)) {
      return;
    }
    director->getScheduler()->update(kTickDelta);
    tick(kTickDelta);
  }
}

void TestDriver::tick(const float delta) {
  if (_isQuitting) {
    return;
  }

  if (!_isRunning) {
    pickUpCmdFile();
    if (!_isRunning) {
      return;
    }
  }

  _elapsed += delta;
  // Lines that take no time are executed in the same tick.
  while (_isRunning && (!_step || _step(*this))) {
    if (_step) {
      _step = nullptr;
      const string& line = _lines[_nextLineIdx - 1];
      _results.push_back((_hasSucceeded ? "ok: " : "error: ") + line + (_msg.empty() ? "" : " -> " + _msg));
      VGLOG(LOG_INFO, "Test driver: %s", _results.back().c_str());
    }
    if (_isQuitting || _nextLineIdx >= _lines.size()) {
      finish();
      return;
    }
    startNextLine();
  }
}

void TestDriver::pickUpCmdFile() {
  const fs::path cmdFilePath = _dir / kCmdFile;
  error_code ec;
  if (!fs::exists(cmdFilePath, ec)) {
    return;
  }

  _lines.clear();
  _results.clear();
  _nextLineIdx = 0;

  ifstream fin{cmdFilePath};
  for (string line; std::getline(fin, line);) {
    string_util::strip(line);
    if (!line.empty() && line.front() != '#') {
      _lines.push_back(line);
    }
  }
  fin.close();

  fs::remove(_dir / kDoneFile, ec);
  fs::remove(cmdFilePath, ec);
  if (ec) {
    VGLOG(LOG_ERR, "Test driver failed to remove [%s]: %s", cmdFilePath.c_str(), ec.message().c_str());
    return;  // or else the same lines would be executed forever
  }
  _isRunning = true;
}

void TestDriver::startNextLine() {
  static const unordered_map<string, void (TestDriver::*)(const Args&)> handlers = {
    {"wait",            &TestDriver::wait            },
    {"waitgame",        &TestDriver::waitGame        },
    {"key",             &TestDriver::key             },
    {"keydown",         &TestDriver::keyDown         },
    {"keyup",           &TestDriver::keyUp           },
    {"hold",            &TestDriver::hold            },
    {"cmd",             &TestDriver::cmd             },
    {"shot",            &TestDriver::shot            },
    {"dump",            &TestDriver::dump            },
    {"waitmap",         &TestDriver::waitMap         },
    {"waitdialogueend", &TestDriver::waitDialogueEnd },
    {"skipdialogue",    &TestDriver::skipDialogue    },
    {"speed",           &TestDriver::speed           },
    {"window",          &TestDriver::window          },
    {"quit",            &TestDriver::quit            },
  };

  const string& line = _lines[_nextLineIdx++];
  _elapsed = 0;
  succeed();

  const Args args = string_util::parseArgs(line);
  const auto it = args.empty() ? handlers.end() : handlers.find(args[0]);
  if (it == handlers.end()) {
    fail("unknown line");
    return;
  }
  (this->*(it->second))(args);
}

void TestDriver::finish() {
  _isRunning = false;

  // Whoever is waiting for this file must never see it half-written.
  const fs::path tmpFilePath = _dir / (string{kDoneFile} + ".tmp");
  ofstream fout{tmpFilePath};
  for (const auto& result : _results) {
    fout << result << "\n";
  }
  fout.close();

  error_code ec;
  fs::rename(tmpFilePath, _dir / kDoneFile, ec);
  if (ec) {
    VGLOG(LOG_ERR, "Test driver failed to write [%s]: %s", kDoneFile, ec.message().c_str());
  }
}

void TestDriver::succeed(const string& msg) {
  _hasSucceeded = true;
  _msg = msg;
  _step = [](TestDriver&) { return true; };
}

void TestDriver::fail(const string& msg) {
  _hasSucceeded = false;
  _msg = msg;
  _step = [](TestDriver&) { return true; };
}

void TestDriver::waitUntil(const float timeout, const function<bool ()>& isDone) {
  _step = [timeout, isDone](TestDriver& self) {
    if (isDone()) {
      return true;
    }
    if (self._elapsed < timeout) {
      return false;
    }
    self._hasSucceeded = false;
    self._msg = "timed out" + (self._msg.empty() ? "" : ", last seen: " + self._msg);
    return true;
  };
}

void TestDriver::wait(const Args& args) {
  const auto seconds = args.size() == 2 ? parseSeconds(args[1]) : nullopt;
  if (!seconds) {
    fail("usage: wait <seconds>");
    return;
  }
  const auto deadline = chrono::steady_clock::now() + chrono::duration<double>(*seconds);
  _step = [deadline](TestDriver&) { return chrono::steady_clock::now() >= deadline; };
}

void TestDriver::waitGame(const Args& args) {
  const auto seconds = args.size() == 2 ? parseSeconds(args[1]) : nullopt;
  if (!seconds) {
    fail("usage: waitgame <seconds>");
    return;
  }
  _step = [seconds](TestDriver& self) { return self._elapsed >= *seconds; };
}

void TestDriver::pressFor(const KeyCode keyCode, const float seconds) {
  dispatchKey(keyCode, true);
  _step = [keyCode, seconds, isReleased = false](TestDriver& self) mutable {
    if (!isReleased && self._elapsed >= seconds) {
      dispatchKey(keyCode, false);
      isReleased = true;
    }
    return self._elapsed >= seconds + kTapGap;
  };
}

void TestDriver::key(const Args& args) {
  const auto keyCode = args.size() == 2 ? parseKey(args[1]) : nullopt;
  if (!keyCode) {
    fail("usage: key <KEYNAME>, or unknown key");
    return;
  }
  pressFor(*keyCode, kTapDuration);
}

void TestDriver::hold(const Args& args) {
  const auto keyCode = args.size() == 3 ? parseKey(args[1]) : nullopt;
  const auto seconds = args.size() == 3 ? parseSeconds(args[2]) : nullopt;
  if (!keyCode || !seconds) {
    fail("usage: hold <KEYNAME> <seconds>, or unknown key");
    return;
  }
  pressFor(*keyCode, *seconds);
}

void TestDriver::keyDown(const Args& args) {
  const auto keyCode = args.size() == 2 ? parseKey(args[1]) : nullopt;
  if (!keyCode) {
    fail("usage: keydown <KEYNAME>, or unknown key");
    return;
  }
  dispatchKey(*keyCode, true);
}

void TestDriver::keyUp(const Args& args) {
  const auto keyCode = args.size() == 2 ? parseKey(args[1]) : nullopt;
  if (!keyCode) {
    fail("usage: keyup <KEYNAME>, or unknown key");
    return;
  }
  dispatchKey(*keyCode, false);
}

void TestDriver::cmd(const Args&) {
  const auto scene = getGameScene();
  if (!scene || !scene->getGameMapManager()->getPlayer()) {
    fail("not in the game");
    return;
  }

  // The quotes matter, so take the line as it is.
  string cmd = _lines[_nextLineIdx - 1].substr(string_view{"cmd"}.size());
  string_util::strip(cmd);

  const auto console = scene->getConsole();
  if (cmd.empty()) {
    fail("usage: cmd <console command>");
  } else if (console->executeCmd(cmd, /*showNotification=*/true, /*saveInHistory=*/true)) {
    succeed();
  } else {
    fail(console->getLastErrMsg());
  }
}

void TestDriver::shot(const Args& args) {
  if (args.size() != 2) {
    fail("usage: shot <path.png>");
    return;
  }
  const fs::path path = resolve(args[1]);

  // The callback may outlive this line if it times out.
  const auto result = make_shared<optional<string>>();
  utils::captureScreen([path, result](RefPtr<Image> image) {
    if (!image) {
      *result = "failed to read the framebuffer";
    } else if (!image->saveToFile(path.native())) {
      *result = "failed to write " + path.native();
    } else {
      *result = "";
    }
  });
  waitUntil(kShotTimeout * _speed, [this, path, result]() {
    if (!result->has_value()) {
      return false;
    }
    _hasSucceeded = (*result)->empty();
    _msg = _hasSucceeded ? path.native() : **result;
    return true;
  });
}

void TestDriver::dump(const Args& args) {
  if (args.size() != 2) {
    fail("usage: dump <path.json>");
    return;
  }
  const fs::path path = resolve(args[1]);
  ofstream fout{path};
  fout << Snapshot{}.build() << "\n";
  fout.close();
  fout ? succeed(path.native()) : fail("failed to write " + path.native());
}

void TestDriver::waitMap(const Args& args) {
  const auto timeout = args.size() == 3 ? parseSeconds(args[2]) : nullopt;
  if (!timeout) {
    fail("usage: waitmap <substring> <timeoutSec>");
    return;
  }
  waitUntil(*timeout, [this, name = args[1]]() {
    const auto scene = getGameScene();
    if (!isMapReady(scene)) {
      return false;
    }
    _msg = scene->getGameMapManager()->getGameMap()->getTmxTiledMapFilePath();
    return string_util::contains(_msg, name);
  });
}

void TestDriver::waitDialogueEnd(const Args& args) {
  const auto timeout = args.size() == 2 ? parseSeconds(args[1]) : nullopt;
  if (!timeout) {
    fail("usage: waitdialogueend <timeoutSec>");
    return;
  }
  waitUntil(*timeout, []() {
    const auto scene = getGameScene();
    return !scene || !isDialogueOngoing(scene);
  });
}

// Press ENTER until the dialogue has ended or the player has to choose something.
void TestDriver::skipDialogue(const Args& args) {
  const auto timeout = args.size() == 2 ? parseSeconds(args[1]) : nullopt;
  if (!timeout) {
    fail("usage: skipdialogue <timeoutSec>");
    return;
  }

  struct State {
    string lines;
    string lastLine;
    float nextKeyEventAt{};
    bool isPressed{};
  };
  const auto state = make_shared<State>();

  waitUntil(*timeout, [this, state]() {
    const auto scene = getGameScene();
    const bool hasEnded = !scene || !isDialogueOngoing(scene);
    const bool hasOptions = scene && isDialogueMenuVisible(scene);

    if (scene) {
      const string line = scene->getDialogueManager()->getSubtitles()->getCurrentText();
      if (line != state->lastLine && !line.empty()) {
        state->lines += (state->lines.empty() ? "" : " | ") + line;
      }
      state->lastLine = line;
    }

    if (hasEnded || hasOptions) {
      if (state->isPressed) {
        dispatchKey(KeyCode::KEY_ENTER, false);
        state->isPressed = false;
      }
      _msg = "[" + state->lines + "]";
      if (hasOptions) {
        string options;
        for (const auto& option : getDialogueOptions(scene)) {
          options += (options.empty() ? "" : " | ") + option;
        }
        _msg += " options: [" + options + "]";
      }
      return true;
    }

    if (_elapsed >= state->nextKeyEventAt) {
      state->isPressed = !state->isPressed;
      dispatchKey(KeyCode::KEY_ENTER, state->isPressed);
      state->nextKeyEventAt = _elapsed + kTapGap;
    }
    return false;
  });
}

void TestDriver::speed(const Args& args) {
  const auto factor = args.size() == 2 ? parseSeconds(args[1]) : nullopt;
  if (!factor || *factor < 1 || *factor > kMaxSpeed || *factor != floor(*factor)) {
    fail("usage: speed <whole number from 1 to " + to_string(kMaxSpeed) + ">");
    return;
  }
  _speed = static_cast<int>(*factor);
}

// Where the window is, and whether it has got in the way of anything.
void TestDriver::window(const Args&) {
#if (AX_TARGET_PLATFORM == AX_PLATFORM_MAC)
  succeed(describeWindow());
#else
  fail("only supported on macOS");
#endif
}

void TestDriver::quit(const Args&) {
  _isQuitting = true;
  Director::getInstance()->end();
}

fs::path TestDriver::resolve(const string& path) const {
  const fs::path resolved = fs::path{path}.is_absolute() ? fs::path{path} : _dir / path;
  error_code ec;
  fs::create_directories(resolved.parent_path(), ec);
  return resolved;
}

}  // namespace requiem
