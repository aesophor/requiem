// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_TIMED_LABEL_SERVICE_H_
#define REQUIEM_UI_TIMED_LABEL_SERVICE_H_

#include <deque>
#include <string>
#include <utility>
#include <vector>

#include <axmol.h>
#include <2d/Label.h>

#include "ui/Colorscheme.h"

namespace requiem {

class TimedLabelService {
 public:
  struct TimedLabel {
    using Alignment = ax::Vec2;
    static inline Alignment kLeft = {0, 1};
    static inline Alignment kCenter = {0.5, 1};
    static inline Alignment kRight = {1, 1};

    TimedLabel(const std::string& text, const float lifetime, const TimedLabel::Alignment alignment);

    bool operator== (const TimedLabel& other) {
      return label == other.label;
    }

    ax::Label* label;
    float lifetime;
    float timer{};
  };

  virtual ~TimedLabelService() = default;

  void update(const float delta);
  // During a dialogue or a narration, the message is held back until it ends, so that
  // e.g. an item isn't announced before the line that hands it over. The same goes for
  // an open window, which would cover the message. What's already shown is hidden meanwhile.
  void show(const std::string& message, const ax::Color4B& textColor=colorscheme::kWhite);
  // Removes all messages, including those which are held back.
  void clear();
  // While muted, show() does nothing.
  inline void setMuted(const bool muted) { _isMuted = muted; }
  inline ax::Layer* getLayer() const { return _layer; }

 private:
  void addLabel(const std::string& message, const ax::Color4B& textColor);

 protected:
  TimedLabelService(const float startingX, const float startingY,
                    const uint8_t maxLabelCount, const uint8_t labelLifetime,
                    const TimedLabelService::TimedLabel::Alignment alignment);

  static inline constexpr float _kMoveUpDuration = .2f;
  static inline constexpr float _kFadeDuration = 1.0f;
  static inline constexpr float _kDeltaX = 0.0f;
  static inline constexpr float _kDeltaY = 13.0f;

  ax::Layer* _layer;
  std::deque<TimedLabelService::TimedLabel> _labelQueue;
  std::vector<std::pair<std::string, ax::Color4B>> _heldMessages;

  bool _isMuted{};

  const float _kStartingX;
  const float _kStartingY;
  const uint8_t _kMaxLabelCount;
  const uint8_t _kLabelLifetime;
  const TimedLabelService::TimedLabel::Alignment _kAlignment;
};

}  // namespace requiem

#endif  // REQUIEM_UI_TIMED_LABEL_SERVICE_H_
