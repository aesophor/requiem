// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_DIALOGUE_SUBTITLES_H_
#define REQUIEM_UI_DIALOGUE_SUBTITLES_H_

#include <string>
#include <queue>

#include <axmol.h>
#include <2d/Label.h>
#include <ui/UIImageView.h>
#include "Controllable.h"

namespace requiem {

class Subtitles : public Controllable {
 public:
  Subtitles();
  virtual ~Subtitles() override = default;

  void update(const float delta);
  virtual void handleInput() override;  // Controllable

  void addSubtitle(const std::string& subtitle);
  void beginSubtitles();
  void endSubtitles();
  void finishCurrentSubtitle();
  void showNextSubtitle();
  void reset();

  inline ax::Layer* getLayer() const { return _layer; }
  inline bool isOngoing() const { return _isOngoing; }
  inline bool isTransitioning() const { return _isTransitioning; }
  // How much of the screen is covered at the bottom (and at the top) once the letterboxes are in place.
  // Zero if there aren't any, or if they are on their way out.
  float getLowerCoveredHeight() const;
  float getUpperCoveredHeight() const;
  // The one who has spoken most recently, e.g. "Joanna" or "???". Empty if nobody has.
  inline const std::string& getSpeaker() const { return _speaker; }
  inline const std::string& getCurrentText() const { return _currentSubtitle.text; }

  static constexpr auto kLetterboxTransitionDuration{1.0f};

 private:
  void showNextSubtitleIcon();
  void updateNextSubtitleIcon(const float delta);
  // The HUD and the control hints make room for subtitles, and the HUD also does so for windows.
  void updateVisibility();

  struct Subtitle {
    explicit Subtitle(const std::string& text);
    std::string text;     // e.g. "Joanna: Hey."
    std::string speaker;  // e.g. "Joanna". Empty if this is a description
    std::string line;     // e.g. "Hey."
  };

  ax::Layer* _layer;
  ax::Label* _speakerLabel;
  ax::Label* _label;
  ax::ui::ImageView* _nextSubtitleIcon;
  ax::ui::ImageView* _upperLetterbox;
  ax::ui::ImageView* _lowerLetterbox;

  std::queue<Subtitles::Subtitle> _subtitleQueue;
  Subtitles::Subtitle _currentSubtitle{""};
  std::string _speaker;
  bool _isOngoing{};
  bool _isTransitioning{};
  bool _isEnding{};
  float _timer{};
  float _nextSubtitleIconTimer{};
};

}  // namespace requiem

#endif  // REQUIEM_UI_DIALOGUE_SUBTITLES_H_
