// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_SCENE_MAIN_MENU_SCENE_H_
#define REQUIEM_SCENE_MAIN_MENU_SCENE_H_

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include <axmol.h>
#include <2d/Label.h>
#include <ui/UIImageView.h>

#include "Controllable.h"
#include "input/InputManager.h"

namespace requiem {

class MainMenuScene final : public ax::Scene, public Controllable {
 public:
  CREATE_FUNC(MainMenuScene);
  virtual ~MainMenuScene() = default;

  virtual bool init() override; // ax::Scene
  virtual void onEnter() override; // ax::Scene
  virtual void update(const float delta) override; // ax::Scene
  virtual void handleInput() override; // Controllable

 private:
  enum Option {
    NEW_GAME,
    LOAD_GAME,
    EXIT,
    SIZE
  };

  static inline constexpr std::array<std::string_view, MainMenuScene::Option::SIZE> _kOptionStr = {{
    "New Game",
    "Load Game",
    "Exit",
  }};
  static inline constexpr const char* _kCopyrightStr = "© 2018-2025 Aesophor Softworks";
  static inline constexpr const char* _kVersionStr = "0.3.0";
  static inline constexpr int _kMenuOptionGap = 20;
  static inline constexpr int _kFooterLabelPadding = 10;
  static inline constexpr const char* _kBackgroundFile = "mainmenu_bg_town.png";
  static inline constexpr const char* _kTitleStr = "REQUIEM";
  static inline constexpr int _kTitleScale = 3;
  static inline constexpr int _kTitleOffsetY = 30;
  static inline constexpr int _kMenuOffsetY = -40;  // from the center of the screen

  void select(const int index);

  ax::ui::ImageView* _background;
  std::vector<ax::Label*> _labels;
  ax::Label* _messageLabel;
  int _current{};
  bool _canLoadGame{};
};

}  // namespace requiem

#endif  // REQUIEM_SCENE_MAIN_MENU_SCENE_H_
