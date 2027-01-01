// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_GAMEPLAY_HOME_MUSIC_H_
#define REQUIEM_GAMEPLAY_HOME_MUSIC_H_

#include <string>

namespace requiem {

class GameMap;

// The music that the player has chosen with the music box. It plays at home, as long as
// the music box stands there.
class HomeMusic final {
 public:
  // Switch to the next track right away. The player must be at home.
  // @return the title of the new track
  std::string playNext();

  // Play what should play on `gameMap`, unless it's already playing.
  void updateBgm(const GameMap& gameMap) const;
  // What should play on `gameMap`, or empty if it should be quiet.
  std::string getBgmFilePathFor(const GameMap& gameMap) const;

  // The id of the chosen track, or empty if it's the home map's own bgm.
  inline const std::string& getTrackId() const { return _trackId; }
  // An unknown id is ignored.
  void setTrackId(const std::string& trackId);

 private:
  std::string _trackId;
};

}  // namespace requiem

#endif  // REQUIEM_GAMEPLAY_HOME_MUSIC_H_
