// Copyright (c) 2018-2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UTIL_TEST_DRIVER_H_
#define REQUIEM_UTIL_TEST_DRIVER_H_

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <axmol.h>

namespace requiem {

// Lets a script play the game through files instead of a real keyboard.
// It does nothing at all unless the environment variable REQUIEM_TEST_DIR is set.
//
// Every frame it looks for $REQUIEM_TEST_DIR/cmd.txt, executes its lines one by one
// (see `handlers` in TestDriver.cc), and then writes one result per line to done.txt.
// See also tools/playtest.sh.
class TestDriver final {
 public:
  static TestDriver& the();

  // Call these right before and right after the window is created. If the test driver is
  // requested, the window is never shown and the app is never activated, so that play-tests
  // don't disturb anyone. With REQUIEM_TEST_SHOW=1 it's shown on the built-in screen of a
  // MacBook, behind all other windows.
  static void prepareWindow(const ax::Size& size);
  static void showWindow();

  // Must be called after the first scene has been run.
  void startIfRequested();

 private:
  // Called once per tick until it returns true.
  using Step = std::function<bool (TestDriver&)>;
  using Args = std::vector<std::string>;

  TestDriver() = default;

  void onAfterUpdate();
  void tick(const float delta);
  void pickUpCmdFile();
  void startNextLine();
  void finish();

  void succeed(const std::string& msg = "");
  void fail(const std::string& msg);
  // Keep on calling `isDone` for at most `timeout` in-game seconds.
  void waitUntil(const float timeout, const std::function<bool ()>& isDone);

  void wait(const Args& args);
  void waitGame(const Args& args);
  void key(const Args& args);
  void keyDown(const Args& args);
  void keyUp(const Args& args);
  void hold(const Args& args);
  void cmd(const Args& args);
  void shot(const Args& args);
  void dump(const Args& args);
  void waitMap(const Args& args);
  void waitDialogueEnd(const Args& args);
  void skipDialogue(const Args& args);
  void speed(const Args& args);
  void window(const Args& args);
  void quit(const Args& args);

  void pressFor(const ax::EventKeyboard::KeyCode keyCode, const float seconds);
  std::filesystem::path resolve(const std::string& path) const;

  std::filesystem::path _dir;
  std::vector<std::string> _lines;
  std::vector<std::string> _results;
  size_t _nextLineIdx{};
  bool _isRunning{};
  bool _isQuitting{};

  // The line being executed.
  Step _step;
  bool _hasSucceeded{};
  std::string _msg;
  float _elapsed{};  // in-game seconds since the line was started

  int _speed{1};
};

}  // namespace requiem

#endif  // REQUIEM_UTIL_TEST_DRIVER_H_
