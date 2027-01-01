// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_QUEST_QUEST_BOOK_H_
#define REQUIEM_QUEST_QUEST_BOOK_H_

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Quest.h"

namespace requiem {

class QuestBook final {
 public:
  friend class GameState;
  
  QuestBook();
  virtual ~QuestBook() = default;

  void update(const Quest::Objective::Type objectiveType);

  void reset();
  bool unlockQuest(Quest* quest);
  bool startQuest(Quest* quest);
  bool setStage(Quest* quest, const int stageIdx);
  bool markCompleted(Quest* quest);

  bool unlockQuest(const std::string& questJsonFilePath);
  bool startQuest(const std::string& questJsonFilePath);
  bool setStage(const std::string&, const int stageIdx);
  bool markCompleted(const std::string& questJsonFilePath);

  std::vector<Quest*> getAllQuests() const;
  std::optional<Quest*> getQuest(const std::string& questJsonFilePath) const;
  inline const std::vector<Quest*>& getInProgressQuests() const { return _inProgressQuests; }
  inline const std::vector<Quest*>& getCompletedQuests() const { return _completedQuests; }

 private:
  bool isInProgress(const Quest* quest) const;
  // Move an in-progress quest to the given stage, and then execute
  // the cmds of the stage it has just left.
  void moveToStage(Quest* quest, const int stageIdx);

  std::unordered_map<std::string, std::unique_ptr<Quest>> _questMapper;
  std::vector<Quest*> _inProgressQuests;
  std::vector<Quest*> _completedQuests;
};

} // namespace requiem

#endif // REQUIEM_QUEST_QUEST_BOOK_H_
