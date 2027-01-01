// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_HUD_NOTIFICATIONS_H_
#define REQUIEM_UI_HUD_NOTIFICATIONS_H_

#include <string>
#include <utility>
#include <vector>

#include "ui/TimedLabelService.h"

namespace requiem {

class Notifications final : public TimedLabelService {
 public:
  Notifications();
  virtual ~Notifications() override = default;

  // During a dialogue or a narration, the message is held back until it ends, so that
  // e.g. an item isn't announced before the line that hands it over. The same goes for
  // an open window, which would cover the message.
  virtual void show(const std::string& message, const ax::Color4B& textColor=colorscheme::kWhite) override;  // TimedLabelService

  void update(const float delta);
  // e.g. "Peach", or "Peach x3" for more than one.
  static std::string toItemText(const std::string& itemName, const int amount);

  inline void clearHeldMessages() { _heldMessages.clear(); }

 private:
  std::vector<std::pair<std::string, ax::Color4B>> _heldMessages;
};

}  // namespace requiem

#endif  // REQUIEM_UI_HUD_NOTIFICATIONS_H_
