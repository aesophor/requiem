// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "HomeMusic.h"

#include <algorithm>
#include <array>

#include "Audio.h"
#include "map/GameMap.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/Logger.h"

using namespace std;

namespace requiem {

namespace {

constexpr char kMusicBox[] = "Data/item/furniture/music_box.json";

struct Track final {
  const char* id;  // written to save files
  const char* title;
  const char* bgmFilePath;
};

// The first one stands for the bgm of the home map.
constexpr array<Track, 6> kTracks = {{
  {"",                "Sugar Cookie",    ""},
  {"tea_time",        "Tea Time",        "Music/Daystar - Tea Time.mp3"},
  {"breeze",          "Breeze",          "Music/Breeze.mp3"},
  {"mary_only_knows", "Mary Only Knows", "Music/Mary Only Knows.mp3"},
  {"hes_gone",        "He's Gone",       "Music/He's Gone.mp3"},
  {"off",             "Off",             ""},
}};

constexpr auto kOffTrackId = kTracks.back().id;

auto findTrack(const string& trackId) {
  return std::find_if(kTracks.begin(), kTracks.end(), [&trackId](const Track& track) { return track.id == trackId; });
}

}  // namespace

string HomeMusic::playNext() {
  auto it = findTrack(_trackId);
  if (it == kTracks.end() || ++it == kTracks.end()) {
    it = kTracks.begin();
  }
  _trackId = it->id;

  updateBgm(*SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager()->getGameMap());
  return it->title;
}

void HomeMusic::updateBgm(const GameMap& gameMap) const {
  // Compare with what is really playing, since we may have left during a boss fight.
  const string bgmFilePath = getBgmFilePathFor(gameMap);
  if (bgmFilePath.empty()) {
    Audio::the().stopBgm();
  } else if (Audio::the().getBgmFilePath() != bgmFilePath) {
    Audio::the().playBgm(bgmFilePath);
  }
}

string HomeMusic::getBgmFilePathFor(const GameMap& gameMap) const {
  const auto homeDecor = SceneManager::the().getCurrentScene<GameScene>()->getHomeDecor();
  if (_trackId.empty() || !homeDecor->isHome(gameMap) || !homeDecor->hasPiece(kMusicBox)) {
    return gameMap.getBgmFilePath();
  }
  return _trackId == kOffTrackId ? "" : findTrack(_trackId)->bgmFilePath;
}

void HomeMusic::setTrackId(const string& trackId) {
  if (findTrack(trackId) == kTracks.end()) {
    VGLOG(LOG_ERR, "Unknown home music track: [%s].", trackId.c_str());
    return;
  }
  _trackId = trackId;
}

}  // namespace requiem
