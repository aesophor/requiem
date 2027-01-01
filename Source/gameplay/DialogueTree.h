// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_GAMEPLAY_DIALOGUE_TREE_H_
#define REQUIEM_GAMEPLAY_DIALOGUE_TREE_H_

#include <filesystem>
#include <string>
#include <vector>
#include <memory>
#include <unordered_map>

#include <rapidjson/document.h>

#include "Importable.h"

namespace requiem {

class Npc;

class DialogueTree : public Importable {
 public:
  DialogueTree(const std::filesystem::path& jsonFilePath, Npc* owner) : _owner{owner} {
    import(jsonFilePath);
  }
  DialogueTree(const DialogueTree&) = delete;
  DialogueTree& operator=(const DialogueTree&) = delete;
  // Every node points back to its tree, so a tree must stay where it is.
  DialogueTree(DialogueTree&&) = delete;
  DialogueTree& operator=(DialogueTree&&) = delete;

  virtual ~DialogueTree() override = default;

  virtual void update();

  class Node final {
    friend class DialogueTree;

   public:
    enum class Type {
      CHILDREN,
      CHILDREN_ON_EXEC_FAIL,
    };

    explicit Node(DialogueTree* tree) : _tree{tree} {}

    inline const std::string& getNodeName() const { return _nodeName; }
    inline const std::vector<std::string>& getLines() const { return _lines; }
    inline const std::vector<std::string>& getCmds() const { return _cmds; }
    inline const std::string& getChildrenRef() const { return _childrenRef; }
    inline const std::string& getCondition() const { return _condition; }

    // Only return the nodes whose condition currently holds.
    std::vector<Node*> getChildren() const;
    std::vector<Node*> getChildrenOnExecFail() const;

   private:
    // The node which keeps the children of this node. See the comment below.
    const Node* getChildrenOwner() const;

    DialogueTree* _tree;

    std::string _nodeName;  // only required when `childrenRef` exists. See comment below.
    std::vector<std::string> _lines;
    std::vector<std::string> _cmds;  // the command to execute after all lines are shown.

    std::string _condition;  // this node is only available if this holds (optional). See StoryFlags.h

    // We have two (mutually exclusive) methods for keeping children:
    //
    // (a) childrenRef: we reference another node's children by its `nodeName`.
    //                               ~~~~~~~~~~~~               ~~~
    //                                    |______________________|
    // (b) children: we actually keep unique_ptr<Node> to the nodes.
    std::string _childrenRef;
    std::vector<std::unique_ptr<Node>> _children;
    std::vector<std::unique_ptr<Node>> _childrenOnExecFail;
  };


  virtual void import(const std::filesystem::path& jsonFilePath) override;  // Importable

  // What the owner says first. It may be different every day, but it stays the same within a day.
  const std::vector<std::string>& getGreetingLines() const;
  // A node with a single line, which ends the dialogue. It's valid until the next call.
  DialogueTree::Node* createReplyNode(const std::string& line);

  void clear();
  DialogueTree::Node* getNode(const std::string& nodeName) const;
  inline bool isEmpty() const { return !_rootNode; }
  inline DialogueTree::Node* getRootNode() const { return _rootNode.get(); }
  inline DialogueTree::Node* getCurrentNode() const { return _currentNode; }
  inline void setCurrentNode(DialogueTree::Node* node) { _currentNode = node; }
  inline bool isGiftNode(const DialogueTree::Node* node) const { return node && node == _giftNode; }
  inline void resetCurrentNode() { _currentNode = _rootNode.get(); }

 private:
  // An alternative to the lines of the root node.
  struct Greeting final {
    std::string condition;  // see StoryFlags.h
    std::vector<std::string> lines;
    int priority{};
  };

  void importGreetings(const rapidjson::Value& json);
  void addGiftDialogue();
  void insertBeforeLeave(std::unique_ptr<Node> node);
  void addAllyDialogueToRootNode();
  void addTradingDialogue();

  // <nodeName, DialogueTree::Node*>
  std::unordered_map<std::string, DialogueTree::Node*> _nodes;
  std::unique_ptr<DialogueTree::Node> _rootNode;
  DialogueTree::Node* _currentNode{};
  std::vector<Greeting> _greetings;
  std::unique_ptr<DialogueTree::Node> _replyNode;

  DialogueTree::Node* _toggleJoinPartyNode{};
  DialogueTree::Node* _toggleWaitNode{};
  DialogueTree::Node* _tradeNode{};
  DialogueTree::Node* _giftNode{};

  bool _isQuestDialogueTree{};
  Npc* _owner{};
};

// This alias improves code readability in ui/pause_menu/DialogueListView.cc
using Dialogue = DialogueTree::Node;

}  // namespace requiem

#endif  // REQUIEM_GAMEPLAY_DIALOGUE_TREE_H_
