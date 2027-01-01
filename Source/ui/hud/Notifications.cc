// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Notifications.h"

#include "util/StringUtil.h"

using namespace std;
USING_NS_AX;

namespace requiem {

namespace {

constexpr float kStartingX = 10.0f;
constexpr float kStartingY = 25.0f;
constexpr int kMaxLabelCount = 10;
constexpr uint8_t kMaxLabelLifetime = 5;

}  // namespace

Notifications::Notifications()
    : TimedLabelService{kStartingX, kStartingY, kMaxLabelCount, kMaxLabelLifetime, TimedLabelService::TimedLabel::kLeft} {}

string Notifications::toItemText(const string& itemName, const int amount) {
  return amount > 1 ? string_util::format("%s x%d", itemName.c_str(), amount) : itemName;
}

}  // namespace requiem
