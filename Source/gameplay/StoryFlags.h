// Copyright (c) 2018-2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_GAMEPLAY_STORY_FLAGS_H_
#define REQUIEM_GAMEPLAY_STORY_FLAGS_H_

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util/Logger.h"

namespace requiem {

// Named integers that record what has happened in the story.
// A flag that has never been set reads as 0.
// Some names are virtual: their values are computed by the game, and they can't be set.
class StoryFlags final {
 public:
  using VirtualFlagResolver = std::function<int (const std::string& name)>;

  // day, hour: the in-game time
  // in_riverside: 1 if the current map belongs to Riverside
  // joanna_following: 1 if Joanna is in the party and isn't waiting anywhere
  // inn_room_rented: 1 if the player has the room at the inn of Riverside
  // hearts_<villager id>, today_<key>: see Friendship.h
  static bool isVirtualName(const std::string& name) {
    return name == "day" || name == "hour" || name == "in_riverside" || name == "joanna_following" ||
           name == "inn_room_rented" ||
           name.starts_with("hearts_") || name.starts_with("today_");
  }

  static bool isValidName(const std::string& name) {
    return !name.empty() && std::all_of(name.begin(), name.end(), [](const char c) {
      return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
  }

  static std::optional<int> parseInt(const std::string& s) {
    int value{};
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    return (ec == std::errc{} && ptr == s.data() + s.size()) ? std::optional<int>{value} : std::nullopt;
  }

  int get(const std::string& name) const {
    if (isVirtualName(name)) {
      return _virtualFlagResolver ? _virtualFlagResolver(name) : 0;
    }
    const auto it = _flags.find(name);
    return it != _flags.end() ? it->second : 0;
  }

  void set(const std::string& name, const int value) { _flags[name] = value; }

  void add(const std::string& name, const int delta) {
    const int64_t sum = static_cast<int64_t>(get(name)) + delta;
    set(name, static_cast<int>(std::clamp<int64_t>(sum,
                                                   std::numeric_limits<int>::min(),
                                                   std::numeric_limits<int>::max())));
  }

  void clear() { _flags.clear(); }

  void setVirtualFlagResolver(VirtualFlagResolver resolver) { _virtualFlagResolver = std::move(resolver); }

  const std::map<std::string, int>& getAll() const { return _flags; }

  // Evaluates "<flag> <op> <int>", or several of these joined by " && ".
  // <op> is one of: eq ne lt le gt ge == != < <= > >=
  // An empty condition is true.
  // @return std::nullopt if the condition is malformed.
  std::optional<bool> tryEvaluate(const std::string& condition) const {
    std::istringstream iss{condition};
    std::vector<std::string> tokens;
    for (std::string token; iss >> token;) {
      tokens.push_back(std::move(token));
    }
    if (tokens.empty()) {
      return true;
    }

    // Each term takes 3 tokens, and there's one "&&" between two terms.
    if (tokens.size() % 4 != 3) {
      return std::nullopt;
    }

    bool result = true;
    for (size_t i = 0; i < tokens.size(); i += 4) {
      if (i > 0 && tokens[i - 1] != "&&") {
        return std::nullopt;
      }
      const std::optional<int> rhs = parseInt(tokens[i + 2]);
      if (!isValidName(tokens[i]) || !rhs.has_value()) {
        return std::nullopt;
      }
      const std::optional<bool> isTermTrue = compare(get(tokens[i]), tokens[i + 1], *rhs);
      if (!isTermTrue.has_value()) {
        return std::nullopt;
      }
      result = result && *isTermTrue;
    }
    return result;
  }

  // Same as above, but a malformed condition is logged and evaluates to false.
  bool evaluate(const std::string& condition) const {
    const std::optional<bool> result = tryEvaluate(condition);
    if (!result.has_value()) {
      VGLOG(LOG_ERR, "Malformed condition: [%s].", condition.c_str());
    }
    return result.value_or(false);
  }

 private:
  static std::optional<bool> compare(const int lhs, const std::string_view op, const int rhs) {
    if (op == "eq" || op == "==") {
      return lhs == rhs;
    } else if (op == "ne" || op == "!=") {
      return lhs != rhs;
    } else if (op == "lt" || op == "<") {
      return lhs < rhs;
    } else if (op == "le" || op == "<=") {
      return lhs <= rhs;
    } else if (op == "gt" || op == ">") {
      return lhs > rhs;
    } else if (op == "ge" || op == ">=") {
      return lhs >= rhs;
    }
    return std::nullopt;
  }

  std::map<std::string, int> _flags;
  VirtualFlagResolver _virtualFlagResolver;
};

}  // namespace requiem

#endif  // REQUIEM_GAMEPLAY_STORY_FLAGS_H_
