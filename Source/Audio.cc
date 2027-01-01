// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Audio.h"

#include <cstdlib>

#include <audio/AudioEngine.h>

namespace fs = std::filesystem;
using namespace std;
USING_NS_AX;

namespace requiem {

namespace {

AUDIO_ID bgmAudioId{};
float bgmVolume{1.0f};

// Play-tests always run silently, see util/TestDriver.h. Only this process is muted,
// never the system's audio.
// The music still "plays" at volume 0, so that switching the bgm can be tested.
constexpr char kTestDirEnvVar[] = "REQUIEM_TEST_DIR";

bool isMuted() {
  static const bool muted = std::getenv(kTestDirEnvVar) != nullptr;
  return muted;
}

}  // namespace

Audio& Audio::the() {
  static Audio instance;
  return instance;
}

void Audio::playSfx(const fs::path& filePath) {
  AudioEngine::play2d(filePath.c_str(), /*loop=*/false, /*volume=*/isMuted() ? 0.0f : 1.0f);
}

void Audio::playBgm(const fs::path& filePath) {
  if (bgmAudioId) {
    stopBgm();
    bgmAudioId = {};
  }

  bgmAudioId = AudioEngine::play2d(filePath.c_str(), /*loop=*/true, /*volume=*/isMuted() ? 0.0f : bgmVolume);
  _bgmFilePath = filePath;
}

void Audio::stopBgm() {
  AudioEngine::stop(bgmAudioId);
  _bgmFilePath.clear();
}

void Audio::setBgmVolume(const float volume) {
  bgmVolume = volume;
  AudioEngine::setVolume(bgmAudioId, isMuted() ? 0.0f : bgmVolume);
}

}  // namespace requiem
