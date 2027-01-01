// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Quest.h"

#include <algorithm>

#include "quest/CollectItemObjective.h"
#include "quest/GeneralObjective.h"
#include "quest/InteractWithTargetObjective.h"
#include "quest/KillTargetObjective.h"
#include "util/JsonUtil.h"
#include "util/Logger.h"
#include "util/StringUtil.h"

using namespace std;

namespace requiem {

void Quest::import(const fs::path& jsonFilePath) {
  _questProfile = Quest::Profile{jsonFilePath};
}

void Quest::setCurrentStageIdx(const int stageIdx) {
  _currentStageIdx = stageIdx;
  setQuestDescFromStage(stageIdx);
}

void Quest::setQuestDescFromStage(const int stageIdx) {
  if (stageIdx < 0 || stageIdx >= static_cast<int>(_questProfile.stages.size())) {
    return;
  }

  const string& questDesc = _questProfile.stages[stageIdx].questDesc;
  if (!questDesc.empty()) {
    _questProfile.desc = questDesc;
    _questDescStageIdx = stageIdx;
  }
}

string Quest::Stage::getHint() const {
  switch (objective->getObjectiveType()) {
    case Quest::Objective::Type::GENERAL: {
      auto o = dynamic_cast<GeneralObjective*>(objective.get());
      return o->getDesc();
    }
    case Quest::Objective::Type::KILL: {
      auto o = dynamic_cast<KillTargetObjective*>(objective.get());
      return string_util::format("%s (%d/%d)",
          o->getDesc().c_str(), o->getCurrentAmount(), o->getTargetAmount());
    }
    case Quest::Objective::Type::COLLECT: {
      auto o = dynamic_cast<CollectItemObjective*>(objective.get());
      return string_util::format("%s (%d/%d)",
          o->getDesc().c_str(), o->getCurrentAmount(), o->getAmount());
    }
    /*
    case Quest::Objective::Type::ESCORT:
      break;
    case Quest::Objective::Type::DELIVERY:
      break;
    */
    case Quest::Objective::Type::INTERACT_WITH: {
      auto o = dynamic_cast<InteractWithTargetObjective*>(objective.get());
      return o->getDesc();
    }
    default:
      return "";
  }
}

Quest::Profile::Profile(const fs::path& jsonFilePath) : jsonFilePath{jsonFilePath} {
  rapidjson::Document json = json_util::loadFromFile(jsonFilePath);
  title = json["title"].GetString();
  desc = json["desc"].GetString();

  for (const auto& stageJson : json["stages"].GetArray()) {
    Stage stage;
    const auto objectiveType = static_cast<Quest::Objective::Type>(stageJson["objective"]["objectiveType"].GetInt());
    const auto objectiveDesc = stageJson["objective"]["desc"].GetString();
    switch (objectiveType) {
      case Quest::Objective::Type::GENERAL: {
        stage.objective = std::make_unique<GeneralObjective>(objectiveDesc);
        break;
      }
      case Quest::Objective::Type::KILL: {
        const string targetJsonFilePath = stageJson["objective"]["targetJsonFilePath"].GetString();
        const int targetAmount = stageJson["objective"]["targetAmount"].GetInt();
        stage.objective = std::make_unique<KillTargetObjective>(objectiveDesc, targetJsonFilePath, targetAmount);
        break;
      }
      case Quest::Objective::Type::COLLECT: {
        const string itemJsonFilePath = stageJson["objective"]["itemJsonFilePath"].GetString();
        const int amount = stageJson["objective"]["amount"].GetInt();
        stage.objective = std::make_unique<CollectItemObjective>(objectiveDesc, itemJsonFilePath, amount);
        break;
      }
      case Quest::Objective::Type::INTERACT_WITH: {
        const string targetJsonFilePath = stageJson["objective"]["targetJsonFilePath"].GetString();
        stage.objective = std::make_unique<InteractWithTargetObjective>(objectiveDesc, targetJsonFilePath);
        break;
      }
      case Quest::Objective::Type::ESCORT:
      case Quest::Objective::Type::DELIVERY:
      default: {
        VGLOG(LOG_ERR, "Unsupported objective type [%d] in quest [%s], it can only be advanced by cmds.",
              static_cast<int>(objectiveType), jsonFilePath.c_str());
        stage.objective = std::make_unique<GeneralObjective>(objectiveDesc);
        break;
      }
    }

    if (stageJson.HasMember("questDesc")) {
      stage.questDesc = stageJson["questDesc"].GetString();;
    }

    for (const auto& cmd : stageJson["exec"].GetArray()) {
      stage.cmds.push_back(cmd.GetString());
    }

    stages.emplace_back(std::move(stage));
  }
}

}  // namespace requiem
