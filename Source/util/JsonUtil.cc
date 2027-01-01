// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "JsonUtil.h"

#include <fstream>
#include <stdexcept>

#include <rapidjson/istreamwrapper.h>
#include <rapidjson/ostreamwrapper.h>
#include <rapidjson/writer.h>

#include "util/Logger.h"

using namespace std;

namespace requiem::json_util {

rapidjson::Document loadFromFile(const fs::path& jsonFilePath) {
  ifstream ifs(jsonFilePath);
  if (!ifs.is_open()) {
    VGLOG(LOG_ERR, "Failed to load json: [%s].", jsonFilePath.c_str());
    return {};
  }

  rapidjson::IStreamWrapper isw(ifs);
  rapidjson::Document doc;
  doc.ParseStream(isw);
  return doc;
}

bool saveToFile(const fs::path& jsonFilePath, const rapidjson::Document& json) {
  // Write to a temporary file first, so that a failed write can't damage the old file.
  fs::path tmpFilePath = jsonFilePath;
  tmpFilePath += ".tmp";

  bool isWritten = false;
  {
    ofstream ofs(tmpFilePath);
    if (ofs.is_open()) {
      rapidjson::OStreamWrapper osw(ofs);
      rapidjson::Writer<rapidjson::OStreamWrapper> writer(osw);
      const bool isComplete = json.Accept(writer);
      ofs.close();
      isWritten = isComplete && ofs.good();
    }
  }

  std::error_code ec;
  if (isWritten) {
    fs::rename(tmpFilePath, jsonFilePath, ec);
    if (!ec) {
      return true;
    }
  }

  VGLOG(LOG_ERR, "Failed to write json: [%s].", jsonFilePath.c_str());
  fs::remove(tmpFilePath, ec);
  return false;
}

}  // namespace requiem::json_util
