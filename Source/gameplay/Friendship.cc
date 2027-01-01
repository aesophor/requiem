// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Friendship.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>

#include "Assets.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/JsonUtil.h"
#include "util/Logger.h"
#include "util/RandUtil.h"
#include "util/StringUtil.h"

using namespace std;

namespace requiem {

namespace {

constexpr int kTalkPoints = 1;
constexpr array<int, Friendship::Taste::SIZE> kGiftPoints{3, 2, 1, 0};
constexpr array<const char*, Friendship::Taste::SIZE> kReplyKeys{"loved", "liked", "neutral", "disliked"};
constexpr char kAlreadyGivenKey[] = "alreadyGiven";

int getToday() {
  return SceneManager::the().getCurrentScene<GameScene>()->getInGameTime()->getDay();
}

string pickOne(const vector<string>& lines) {
  return lines.empty() ? "" : lines[rand_util::randInt(0, static_cast<int>(lines.size()) - 1)];
}

vector<string> extractStrings(const rapidjson::Value& obj, const char* key) {
  if (!obj.HasMember(key) || !obj[key].IsArray()) {
    return {};
  }
  return json_util::extractJsonObject<vector<string>>(obj[key]);
}

int extractInt(const rapidjson::Value& obj, const char* key) {
  return obj.HasMember(key) && obj[key].IsInt() ? obj[key].GetInt() : 0;
}

}  // namespace

Friendship::Taste Friendship::Villager::getTaste(const string& itemJsonFilePath) const {
  auto contains = [&itemJsonFilePath](const vector<string>& items) {
    return std::find(items.begin(), items.end(), itemJsonFilePath) != items.end();
  };
  return contains(loves) ? Taste::LOVED :
         contains(likes) ? Taste::LIKED :
         contains(dislikes) ? Taste::DISLIKED : Taste::NEUTRAL;
}

Friendship::Friendship() {
  importVillagers();
}

void Friendship::update() {
  // The notifications are hidden behind the letterbox during a dialogue.
  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  if (_unannouncedIds.empty() || scene->getDialogueManager()->getSubtitles()->isOngoing()) {
    return;
  }

  for (const auto& id : _unannouncedIds) {
    const int hearts = getHearts(id);
    scene->getNotifications()->show(string_util::format("%s: %d %s", getVillager(id)->name.c_str(), hearts,
                                                        hearts == 1 ? "heart" : "hearts"));
  }
  _unannouncedIds.clear();
}

void Friendship::importVillagers() {
  ifstream fin{assets::kVillagersList};
  if (!fin.is_open()) {
    throw runtime_error("Failed to open villagers list: " + assets::kVillagersList.native());
  }

  for (string line; std::getline(fin, line);) {
    string_util::strip(line);
    if (line.empty()) {
      continue;
    }

    const rapidjson::Document json = json_util::loadFromFile(line);
    if (!json.IsObject() || !json.HasMember("friendship")) {
      VGLOG(LOG_ERR, "[%s] has no friendship block.", line.c_str());
      continue;
    }

    const auto& obj = json["friendship"];
    Villager villager;
    villager.id = obj["id"].GetString();
    villager.name = json["name"].GetString();
    villager.loves = extractStrings(obj, "loves");
    villager.likes = extractStrings(obj, "likes");
    villager.dislikes = extractStrings(obj, "dislikes");
    for (int taste = 0; taste < Taste::SIZE; taste++) {
      villager.replies[taste] = extractStrings(obj["replies"], kReplyKeys[taste]);
    }
    villager.alreadyGivenReplies = extractStrings(obj["replies"], kAlreadyGivenKey);
    _villagers.push_back(std::move(villager));
  }
}

void Friendship::onTalkedTo(const string& id) {
  if (!getVillager(id) || hasTalkedToday(id)) {
    return;
  }
  _states[id].lastTalkedDay = getToday();
  addPoints(id, kTalkPoints);
}

string Friendship::receiveGift(const string& id, const string& itemJsonFilePath) {
  const Villager* villager = getVillager(id);
  if (!villager) {
    return "";
  }

  State& state = _states[id];
  state.lastGiftedDay = getToday();
  state.givenItems.insert(itemJsonFilePath);

  const Taste taste = villager->getTaste(itemJsonFilePath);
  addPoints(id, kGiftPoints[taste]);
  return pickOne(villager->replies[taste]);
}

string Friendship::getAlreadyGivenReply(const string& id) const {
  const Villager* villager = getVillager(id);
  return villager ? pickOne(villager->alreadyGivenReplies) : "";
}

bool Friendship::addPoints(const string& id, const int points) {
  if (!getVillager(id)) {
    VGLOG(LOG_ERR, "No such villager: [%s].", id.c_str());
    return false;
  }

  const int oldHearts = getHearts(id);
  State& state = _states[id];
  state.points += std::clamp(points, 0, kMaxPoints - state.points);

  if (getHearts(id) > oldHearts) {
    _unannouncedIds.insert(id);
  }
  return true;
}

int Friendship::getPoints(const string& id) const {
  const State* state = getState(id);
  return state ? state->points : 0;
}

int Friendship::getHearts(const string& id) const {
  return getPoints(id) / kPointsPerHeart;
}

bool Friendship::hasMet(const string& id) const {
  const State* state = getState(id);
  return state && state->lastTalkedDay > 0;
}

bool Friendship::hasTalkedToday(const string& id) const {
  const State* state = getState(id);
  return state && state->lastTalkedDay == getToday();
}

bool Friendship::hasGiftedToday(const string& id) const {
  const State* state = getState(id);
  return state && state->lastGiftedDay == getToday();
}

vector<string> Friendship::filterKnownGifts(const string& id, const vector<string>& itemJsonFilePaths) const {
  vector<string> ret;
  if (const State* state = getState(id)) {
    std::copy_if(itemJsonFilePaths.begin(), itemJsonFilePaths.end(), std::back_inserter(ret),
                 [state](const string& item) { return state->givenItems.contains(item); });
  }
  return ret;
}

void Friendship::markDaily(const string& key) {
  _dailyMarks[key] = getToday();
}

bool Friendship::isMarkedToday(const string& key) const {
  const auto it = _dailyMarks.find(key);
  return it != _dailyMarks.end() && it->second == getToday();
}

vector<string> Friendship::getTodaysMarks() const {
  vector<string> ret;
  for (const auto& [key, _] : _dailyMarks) {
    if (isMarkedToday(key)) {
      ret.push_back(key);
    }
  }
  return ret;
}

const Friendship::Villager* Friendship::getVillager(const string& id) const {
  const auto it = std::find_if(_villagers.begin(), _villagers.end(),
                               [&id](const Villager& villager) { return villager.id == id; });
  return it != _villagers.end() ? &*it : nullptr;
}

const Friendship::State* Friendship::getState(const string& id) const {
  const auto it = _states.find(id);
  return it != _states.end() ? &it->second : nullptr;
}

rapidjson::Value Friendship::serialize(rapidjson::Document::AllocatorType& allocator) const {
  rapidjson::Value villagers(rapidjson::kObjectType);
  for (auto [id, state] : _states) {  // copied, since json_util can't serialize const values
    villagers.AddMember(json_util::makeJsonObject(allocator, id),
                        json_util::serialize(allocator,
                                             make_pair("points", state.points),
                                             make_pair("lastTalkedDay", state.lastTalkedDay),
                                             make_pair("lastGiftedDay", state.lastGiftedDay),
                                             make_pair("givenItems", state.givenItems)),
                        allocator);
  }

  map<string, int> dailyMarks = _dailyMarks;
  rapidjson::Value obj(rapidjson::kObjectType);
  obj.AddMember("villagers", villagers, allocator);
  obj.AddMember("dailyMarks", json_util::makeJsonObject(allocator, dailyMarks), allocator);
  return obj;
}

void Friendship::deserialize(const rapidjson::Value& obj) {
  clear();

  if (obj.HasMember("villagers") && obj["villagers"].IsObject()) {
    for (const auto& [id, stateObj] : obj["villagers"].GetObject()) {
      if (!stateObj.IsObject()) {
        VGLOG(LOG_ERR, "Failed to load the friendship with [%s] from game save.", id.GetString());
        continue;
      }
      State& state = _states[id.GetString()];
      state.points = std::clamp(extractInt(stateObj, "points"), 0, kMaxPoints);
      state.lastTalkedDay = extractInt(stateObj, "lastTalkedDay");
      state.lastGiftedDay = extractInt(stateObj, "lastGiftedDay");
      for (auto& item : extractStrings(stateObj, "givenItems")) {
        state.givenItems.insert(std::move(item));
      }
    }
  }

  if (obj.HasMember("dailyMarks") && obj["dailyMarks"].IsObject()) {
    for (const auto& mark : obj["dailyMarks"].GetObject()) {
      if (mark.value.IsInt()) {
        _dailyMarks[mark.name.GetString()] = mark.value.GetInt();
      }
    }
  }
}

void Friendship::clear() {
  _states.clear();
  _unannouncedIds.clear();
  _dailyMarks.clear();
}

}  // namespace requiem
