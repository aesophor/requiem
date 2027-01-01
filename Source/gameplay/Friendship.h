// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_GAMEPLAY_FRIENDSHIP_H_
#define REQUIEM_GAMEPLAY_FRIENDSHIP_H_

#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <rapidjson/document.h>

namespace requiem {

// How close the player is to the villagers. It never goes down.
// Talking and giving a gift count once per in-game day for each villager.
class Friendship final {
 public:
  enum Taste {
    LOVED,
    LIKED,
    NEUTRAL,
    DISLIKED,
    SIZE
  };

  // Imported from the "friendship" block of a character's json.
  struct Villager final {
    std::string id;
    std::string name;
    std::vector<std::string> loves;
    std::vector<std::string> likes;
    std::vector<std::string> dislikes;
    std::array<std::vector<std::string>, Taste::SIZE> replies;
    std::vector<std::string> alreadyGivenReplies;

    Taste getTaste(const std::string& itemJsonFilePath) const;
  };

  Friendship();

  void update();

  // Call this when a dialogue with this villager starts.
  void onTalkedTo(const std::string& id);

  // Call this after the player has parted with the item.
  // @return what the villager says
  std::string receiveGift(const std::string& id, const std::string& itemJsonFilePath);
  std::string getAlreadyGivenReply(const std::string& id) const;

  // @return false if there's no such villager
  bool addPoints(const std::string& id, int points);

  int getPoints(const std::string& id) const;
  int getHearts(const std::string& id) const;
  bool hasMet(const std::string& id) const;
  bool hasTalkedToday(const std::string& id) const;
  bool hasGiftedToday(const std::string& id) const;
  // Those of `itemJsonFilePaths` which this villager has been given before.
  std::vector<std::string> filterKnownGifts(const std::string& id,
                                            const std::vector<std::string>& itemJsonFilePaths) const;

  // Things that may only happen once a day, see the `markdaily` cmd.
  void markDaily(const std::string& key);
  bool isMarkedToday(const std::string& key) const;
  std::vector<std::string> getTodaysMarks() const;

  const Villager* getVillager(const std::string& id) const;
  inline const std::vector<Villager>& getVillagers() const { return _villagers; }

  rapidjson::Value serialize(rapidjson::Document::AllocatorType& allocator) const;
  void deserialize(const rapidjson::Value& obj);
  void clear();

  static constexpr int kMaxHearts = 5;
  static constexpr int kPointsPerHeart = 4;
  static constexpr int kMaxPoints = kMaxHearts * kPointsPerHeart;

 private:
  struct State final {
    int points{};
    int lastTalkedDay{};  // 0: never
    int lastGiftedDay{};  // 0: never
    std::set<std::string> givenItems;
  };

  void importVillagers();
  const State* getState(const std::string& id) const;

  std::vector<Villager> _villagers;
  std::map<std::string, State> _states;  // <villager id, State>
  std::set<std::string> _unannouncedIds;  // those who have got closer to the player during a dialogue
  std::map<std::string, int> _dailyMarks;  // <key, the last day it was marked>
};

}  // namespace requiem

#endif  // REQUIEM_GAMEPLAY_FRIENDSHIP_H_
