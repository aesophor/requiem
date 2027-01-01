// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_QUEST_KILL_TARGET_OBJECTIVE_H_
#define REQUIEM_QUEST_KILL_TARGET_OBJECTIVE_H_

#include <string>

#include "Quest.h"

namespace requiem {

class KillTargetObjective : public Quest::Objective {
 public:
  KillTargetObjective(const std::string& desc,
                      const std::string& targetJsonFilePath,
                      int targetAmount=1)
      : Quest::Objective{Quest::Objective::Type::KILL, desc},
        _targetJsonFilePath{targetJsonFilePath},
        _targetAmount{targetAmount} {}
  virtual ~KillTargetObjective() = default;

  virtual bool isCompleted() const override {
    return _currentAmount >= _targetAmount;
  }

  inline const std::string& getTargetProfileJsonFilePath() const { return _targetJsonFilePath; }
  inline int getTargetAmount() const { return _targetAmount; }
  inline int getCurrentAmount() const { return _currentAmount; }
  inline void setCurrentAmount(const int currentAmount) { _currentAmount = currentAmount; }
  inline void incrementCurrentAmount() { _currentAmount++; }

 private:
  const std::string _targetJsonFilePath;
  const int _targetAmount;
  int _currentAmount{};
};

}  // namespace requiem

#endif  // REQUIEM_QUEST_KILL_TARGET_OBJECTIVE_H_
