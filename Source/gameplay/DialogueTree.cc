// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "DialogueTree.h"

#include <algorithm>
#include <cassert>
#include <stack>

#include <axmol.h>

#include "character/Npc.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/console/CommandHandler.h"
#include "util/JsonUtil.h"
#include "util/Logger.h"

namespace fs = std::filesystem;
using namespace std;

namespace requiem {

namespace {

vector<Dialogue*> getAvailableNodes(const vector<unique_ptr<Dialogue>>& nodes) {
  const auto storyFlags = SceneManager::the().getCurrentScene<GameScene>()->getStoryFlags();

  vector<Dialogue*> ret;
  for (const auto& node : nodes) {
    if (storyFlags->evaluate(node->getCondition())) {
      ret.push_back(node.get());
    }
  }
  return ret;
}

// The options added by the game go in front of this one, so that it's always the last one.
bool isLeaveLine(const string& line) {
  return line == "Leave." || line == "Nothing.";
}

}  // namespace

void DialogueTree::import(const fs::path& jsonFilePath) {
  if (jsonFilePath.empty()) {
    return;
  }

  VGLOG(LOG_INFO, "Loading dialogue tree...");
  rapidjson::Document json = json_util::loadFromFile(jsonFilePath);
  if (!json.IsObject()) {
    VGLOG(LOG_ERR, "Failed to load dialogue tree from [%s].", jsonFilePath.c_str());
    return;
  }

  // Convert rapidjson tree into our DialogueTree using tree DFS.
  // DFS 大師 !!!!!!! XDDDDDDDDD
  stack<tuple<rapidjson::Value::Object, Node*, Node::Type>> st;  // <jsonObject, parent>
  st.push({json.GetObject(), nullptr, Node::Type::CHILDREN});

  while (!st.empty()) {
    rapidjson::Value::Object jsonNode = std::get<0>(st.top());
    DialogueTree::Node* parent = std::get<1>(st.top());
    const Node::Type nodeType = std::get<2>(st.top());

    st.pop();

    auto node = std::make_unique<DialogueTree::Node>(this);

    if (jsonNode.HasMember("nodeName")) {
      node->_nodeName = jsonNode["nodeName"].GetString();
      _nodes.insert({node->_nodeName, node.get()});
    }

    if (jsonNode.HasMember("condition")) {
      node->_condition = jsonNode["condition"].GetString();
    }

    for (const auto& line : jsonNode["lines"].GetArray()) {
      node->_lines.push_back(line.GetString());
    }
    for (const auto& cmd : jsonNode["exec"].GetArray()) {
      node->_cmds.push_back(cmd.GetString());
    }

    if (jsonNode.HasMember("childrenRef")) {
      node->_childrenRef = jsonNode["childrenRef"].GetString();
    } else {
      // Push this node's children onto the stack in reverse order.
      const auto& children = jsonNode["children"].GetArray();
      for (int i = children.Size() - 1; i >= 0; i--) {
        st.push({children[i].GetObject(), node.get(), Node::Type::CHILDREN});
      }

      if (jsonNode.HasMember("childrenOnExecFail")) {
        const auto& childrenOnExecFail = jsonNode["childrenOnExecFail"].GetArray();
        for (int i = childrenOnExecFail.Size() - 1; i >= 0; i--) {
          st.push({childrenOnExecFail[i].GetObject(), node.get(), Node::Type::CHILDREN_ON_EXEC_FAIL});
        }
      }
    }

    if (!_rootNode) {
      _rootNode = std::move(node);
      _currentNode = _rootNode.get();
    } else {
      assert(parent != nullptr);
      switch (nodeType) {
        case Node::Type::CHILDREN_ON_EXEC_FAIL:
          parent->_childrenOnExecFail.emplace_back(std::move(node));
          break;
        case Node::Type::CHILDREN:
        default:
          parent->_children.emplace_back(std::move(node));
          break;
      }
    }
  }

  importGreetings(json);

  _isQuestDialogueTree = json["isQuestDialogueTree"].GetBool();
  if (!_isQuestDialogueTree) {
    if (!_owner->getNpcProfile().friendshipId.empty()) {
      addGiftDialogue();
    }
    if (_owner->getNpcProfile().isRecruitable) {
      addAllyDialogueToRootNode();
    }
    if (_owner->getNpcProfile().isTradable) {
      addTradingDialogue();
    }
  }

  update();
}

void DialogueTree::importGreetings(const rapidjson::Value& json) {
  if (!json.HasMember("greetings")) {
    return;
  }

  for (const auto& greetingJson : json["greetings"].GetArray()) {
    Greeting greeting;
    greeting.condition = json_util::extract<string>(greetingJson, "condition", "");
    greeting.lines = json_util::extractJsonObject<vector<string>>(greetingJson["lines"]);
    greeting.priority = json_util::extract<int>(greetingJson, "priority", 0);
    _greetings.push_back(std::move(greeting));
  }
}

const vector<string>& DialogueTree::getGreetingLines() const {
  auto scene = SceneManager::the().getCurrentScene<GameScene>();

  // Only those with the highest priority are considered.
  vector<const Greeting*> candidates;
  for (const auto& greeting : _greetings) {
    if (!scene->getStoryFlags()->evaluate(greeting.condition)) {
      continue;
    }
    if (!candidates.empty() && greeting.priority > candidates.front()->priority) {
      candidates.clear();
    }
    if (candidates.empty() || greeting.priority == candidates.front()->priority) {
      candidates.push_back(&greeting);
    }
  }

  if (candidates.empty()) {
    return _rootNode->getLines();
  }
  return candidates[scene->getInGameTime()->getDay() % candidates.size()]->lines;
}

DialogueTree::Node* DialogueTree::createReplyNode(const string& line) {
  _replyNode = std::make_unique<DialogueTree::Node>(this);
  _replyNode->_lines.push_back(line);
  return _replyNode.get();
}

void DialogueTree::clear() {
  _giftNode = nullptr;
  _replyNode = nullptr;
  _greetings.clear();
  _tradeNode = nullptr;
  _toggleWaitNode = nullptr;
  _toggleJoinPartyNode = nullptr;
  _currentNode = nullptr;
  _rootNode = nullptr;
  _nodes.clear();
}

void DialogueTree::addGiftDialogue() {
  auto giftNode = std::make_unique<DialogueTree::Node>(this);
  giftNode->_lines.push_back("Give a gift.");
  _giftNode = giftNode.get();  // see DialogueListView::confirm()
  insertBeforeLeave(std::move(giftNode));
}

void DialogueTree::insertBeforeLeave(unique_ptr<DialogueTree::Node> node) {
  auto& children = _rootNode->_children;
  const auto it = std::find_if(children.begin(), children.end(), [](const auto& child) {
    return !child->_lines.empty() && isLeaveLine(child->_lines.front());
  });
  children.insert(it, std::move(node));
}

void DialogueTree::addAllyDialogueToRootNode() {
  // (1) toggle join/leave (recruit/dismiss) party
  // (2) toggle wait/follow (if this Npc already belongs to a party)
  // A member who isn't respawnable would be gone for good after leaving, so don't offer that.
  if (!_owner->getParty() || _owner->getNpcProfile().isRespawnable) {
    auto toggleJoinPartyNode = std::make_unique<DialogueTree::Node>(this);
    toggleJoinPartyNode->_lines.resize(1);
    toggleJoinPartyNode->_cmds.resize(1);

    _toggleJoinPartyNode = toggleJoinPartyNode.get();
    insertBeforeLeave(std::move(toggleJoinPartyNode));
  }

  if (_owner->getParty()) {
    auto toggleWaitNode = std::make_unique<DialogueTree::Node>(this);
    toggleWaitNode->_lines.resize(1);
    toggleWaitNode->_cmds.resize(1);

    _toggleWaitNode = toggleWaitNode.get();
    insertBeforeLeave(std::move(toggleWaitNode));
  }
}

void DialogueTree::addTradingDialogue() {
  auto tradeNode = std::make_unique<DialogueTree::Node>(this);
  tradeNode->_lines.push_back("Trade.");
  tradeNode->_cmds.push_back(cmd::kTrade);

  _tradeNode = tradeNode.get();
  insertBeforeLeave(std::move(tradeNode));
}

void DialogueTree::update() {
  if (_toggleJoinPartyNode) {
    if (!_owner->isPlayerLeaderOfParty()) {
      _toggleJoinPartyNode->_lines.front() = "Follow me.";
      _toggleJoinPartyNode->_cmds.front() = cmd::kJoinPlayerParty;
    } else {
      _toggleJoinPartyNode->_lines.front() = "It's time for us to part ways";
      _toggleJoinPartyNode->_cmds.front() = cmd::kLeavePlayerParty;
    }
  }

  if (_toggleWaitNode) {
    if (!_owner->isWaitingForPlayer()) {
      _toggleWaitNode->_lines.front() = "Wait here.";
      _toggleWaitNode->_cmds.front() = cmd::kPartyMemberWait;
    } else {
      _toggleWaitNode->_lines.front() = "Continue to follow me.";
      _toggleWaitNode->_cmds.front() = cmd::kPartyMemberFollow;
    }
  }
}

DialogueTree::Node* DialogueTree::getNode(const string& nodeName) const {
  auto it = _nodes.find(nodeName);
  return it == _nodes.end() ? nullptr : it->second;
}

vector<DialogueTree::Node*> DialogueTree::Node::getChildren() const {
  const DialogueTree::Node* node = getChildrenOwner();
  return node ? getAvailableNodes(node->_children) : vector<DialogueTree::Node*>{};
}

vector<DialogueTree::Node*> DialogueTree::Node::getChildrenOnExecFail() const {
  const DialogueTree::Node* node = getChildrenOwner();
  return node ? getAvailableNodes(node->_childrenOnExecFail) : vector<DialogueTree::Node*>{};
}

const DialogueTree::Node* DialogueTree::Node::getChildrenOwner() const {
  if (_childrenRef.empty()) {
    return this;
  }

  const DialogueTree::Node* refNode = _tree->getNode(_childrenRef);
  if (!refNode) {
    VGLOG(LOG_ERR, "Failed to find the dialogue node referenced by childrenRef: [%s].", _childrenRef.c_str());
  }
  return refNode;
}

}  // namespace requiem
