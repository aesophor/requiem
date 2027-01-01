// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "MiscItem.h"

#include "util/JsonUtil.h"

namespace fs = std::filesystem;
using namespace std;

namespace requiem {

MiscItem::MiscItem(const fs::path& jsonFilePath) : Item{jsonFilePath} {
  rapidjson::Document json = json_util::loadFromFile(jsonFilePath);
  if (!json.HasMember("useCmds") || !json["useCmds"].IsArray()) {
    return;
  }
  for (const auto& cmd : json["useCmds"].GetArray()) {
    _useCmds.push_back(cmd.GetString());
  }
}

}  // namespace requiem
