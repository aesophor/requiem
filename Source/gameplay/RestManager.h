// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_GAMEPLAY_REST_MANAGER_H_
#define REQUIEM_GAMEPLAY_REST_MANAGER_H_

#include <functional>

namespace requiem {

// Puts the player to sleep: the screen fades out, the time moves on while it's
// black, and the player wakes up with full health, stamina and magicka.
// The player can also just rest until the evening, which only lets the time pass.
class RestManager final {
 public:
  // Sleep in the player's own bed until kWakeUpHour.
  // @param shouldSave: save the game right after waking up
  // @return false if the player can't sleep right now
  bool sleepAtHome(const bool shouldSave);

  // Sleep for kInnRestHours in a rented room.
  // @return false if the player can't sleep right now
  bool restAtInn();

  // Let the time pass until kEveningHour of the same day. This doesn't count as sleeping.
  // @return false if the player can't rest right now
  bool restUntilEvening();

  // Whether it's early enough to rest until the evening.
  bool isBeforeEvening() const;

  // GameScene ignores all input in the meantime.
  inline bool isResting() const { return _isResting; }

  static constexpr int kWakeUpHour = 7;
  static constexpr int kEveningHour = 17;
  static constexpr int kInnRestHours = 8;

 private:
  bool sleep(const std::function<void ()>& advanceTime, const std::function<void ()>& onAwake);

  // @param whileDark: called when the screen is black
  bool fadeOutAndIn(const std::function<void ()>& whileDark);

  // Called every time the player has slept, no matter where. The time has already moved on,
  // and the game hasn't been saved yet. Whatever lasts until the player sleeps ends here.
  void onPlayerSlept();

  void completeFirstNightAtHome();

  bool _isResting{};
};

}  // namespace requiem

#endif  // REQUIEM_GAMEPLAY_REST_MANAGER_H_
