// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Furniture.h"

#include "util/JsonUtil.h"
#include "util/Logger.h"

namespace fs = std::filesystem;
using namespace std;

namespace requiem {

namespace {

constexpr char kSpritePng[] = "sprite.png";
constexpr char kPlacementFloor[] = "floor";
constexpr char kPlacementWall[] = "wall";

}  // namespace

Furniture::Furniture(const fs::path& jsonFilePath)
    : Item{jsonFilePath},
      _furnitureProfile{jsonFilePath} {}

void Furniture::import(const fs::path& jsonFilePath) {
  Item::import(jsonFilePath);
  _furnitureProfile = Furniture::Profile{jsonFilePath};
}

fs::path Furniture::getSpritePath() const {
  return _itemProfile.textureResDirPath / kSpritePng;
}

Furniture::Profile::Profile(const fs::path& jsonFilePath) {
  rapidjson::Document json = json_util::loadFromFile(jsonFilePath);

  const string placementStr = json["placement"].GetString();
  if (placementStr != kPlacementFloor && placementStr != kPlacementWall) {
    VGLOG(LOG_ERR, "Unknown placement [%s] in [%s].", placementStr.c_str(), jsonFilePath.c_str());
  }
  placement = (placementStr == kPlacementWall) ? Placement::WALL : Placement::FLOOR;

  isFixed = json["isFixed"].GetBool();
  isKeepsake = json_util::extract<bool>(json, "isKeepsake", false);
  for (const auto& cmd : json["interactCmds"].GetArray()) {
    interactCmds.push_back(cmd.GetString());
  }
  interactHint = json["interactHint"].GetString();
}

}  // namespace requiem
