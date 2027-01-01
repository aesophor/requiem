// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_HUD_NOTIFICATIONS_H_
#define REQUIEM_UI_HUD_NOTIFICATIONS_H_

#include <string>

#include "ui/TimedLabelService.h"

namespace requiem {

class Notifications final : public TimedLabelService {
 public:
  Notifications();
  virtual ~Notifications() override = default;

  // e.g. "Peach", or "Peach x3" for more than one.
  static std::string toItemText(const std::string& itemName, const int amount);
};

}  // namespace requiem

#endif  // REQUIEM_UI_HUD_NOTIFICATIONS_H_
