// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_DIALOGUE_DIALOGUE_MENU_H_
#define REQUIEM_UI_DIALOGUE_DIALOGUE_MENU_H_

#include <memory>
#include <string>

#include <axmol.h>
#include <2d/Label.h>
#include <ui/UIImageView.h>
#include "Controllable.h"
#include "ui/dialogue/DialogueListView.h"

namespace requiem {

class Npc;

class DialogueMenu final : public Controllable {
 public:
  DialogueMenu();
  virtual ~DialogueMenu() = default;

  virtual void handleInput() override; // Controllable

  // Shown above the options. May be empty.
  void setTitle(const std::string& title);

  // Make room for the current options. Call this after changing them.
  void updatePosition();

  // Show the control hints of this menu while it's open. Call this on every frame: a window opened
  // by an option may lie on top of this menu, and it may outlive it.
  void updateControlHints();

  ax::Layer* getLayer() const { return _layer; }
  DialogueListView* getDialogueListView() const { return _dialogueListView.get(); }

  // The subtitles look like this menu, so that one can turn into the other without a jump.
  static float getHeight(const int numRows);
  inline float getCurrentHeight() const { return _background->getScaleY(); }
  // The y of the upper edge of the text in the first row, including the title.
  static float getFirstRowY(const int numRows, const float textHeight);

  static constexpr uint8_t kBgOpacity = 190;  // the characters behind it shine through

 private:
  ax::Layer* _layer{};

  ax::ui::ImageView* _background{};
  ax::Label* _title{};
  std::unique_ptr<DialogueListView> _dialogueListView;
};

}  // namespace requiem

#endif  // REQUIEM_UI_DIALOGUE_DIALOGUE_MENU_H_
