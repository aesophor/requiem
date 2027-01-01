// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_CONSOLE_COMMAND_HANDLER_H_
#define REQUIEM_UI_CONSOLE_COMMAND_HANDLER_H_

#include <string>
#include <unordered_map>
#include <vector>

namespace requiem {

namespace cmd {

constexpr char kEcho[] = "echo";
constexpr char kDelayExec[] = "delayexec";
constexpr char kSetBgmVolume[] = "setbgmvolume";
constexpr char kStartQuest[] = "startquest";
constexpr char kSetStage[] = "setstage";
constexpr char kAddItem[] = "additem";
constexpr char kRemoveItem[] = "removeitem";
constexpr char kEquip[] = "equip";
constexpr char kUnequip[] = "unequip";
constexpr char kAddGold[] = "addgold";
constexpr char kRemoveGold[] = "removegold";
constexpr char kAddSkill[] = "addskill";
constexpr char kRemoveSkill[] = "removeskill";
constexpr char kUpdateDialogueTree[] = "updatedialoguetree";
constexpr char kClearDialogueTree[] = "cleardialoguetree";
constexpr char kJoinPlayerParty[] = "joinplayerparty";
constexpr char kLeavePlayerParty[] = "leaveplayerparty";
constexpr char kPartyMemberWait[] = "partymemberwait";
constexpr char kPartyMemberWaitAt[] = "partymemberwaitat";
constexpr char kPartyMemberFollow[] = "partymemberfollow";
constexpr char kDinnerGuest[] = "dinnerguest";
constexpr char kTrade[] = "trade";
constexpr char kKill[] = "kill";
constexpr char kInteract[] = "interact";
constexpr char kNarrate[] = "narrate";
constexpr char kRest[] = "rest";
constexpr char kRentRoomCheckIn[] = "rentroomcheckin";
constexpr char kRentRoomCheckOut[] = "rentroomcheckout";
constexpr char kBeginBossFight[] = "beginbossfight";
constexpr char kSetInGameTime[] = "setingametime";
constexpr char kLoadGameMap[] = "loadgamemap";
constexpr char kMoveToPos[] = "movetopos";
constexpr char kSetPos[] = "setpos";
constexpr char kRetainBodyIfKilled[] = "retainbodyifkilled";
constexpr char kResurrect[] = "resurrect";
constexpr char kSetFlag[] = "setflag";
constexpr char kAddFlag[] = "addflag";
constexpr char kCheckFlag[] = "checkflag";
constexpr char kMarkDaily[] = "markdaily";
constexpr char kAddFriendship[] = "addfriendship";
constexpr char kHomeBed[] = "homebed";
constexpr char kHomeStorage[] = "homestorage";
constexpr char kCook[] = "cook";
constexpr char kHomeMusic[] = "homemusic";
constexpr char kGoHome[] = "gohome";

}  // namespace cmd

class CommandHandler final {
 public:
  bool handle(const std::string& cmd, bool showNotification);

  // Only meaningful if the last call to handle() has returned false.
  inline const std::string& getLastErrMsg() const { return _errMsg; }

  // Drop the cmds that `delayexec` hasn't executed yet.
  inline void cancelDelayedCmds() { ++_sessionId; }

 private:
  void setSuccess();
  void setError(const std::string& errMsg);
  // The cmd has worked, but its answer is "no", which isn't an error.
  void setCheckFailed(const std::string& msg);

  // Command handlers.
  void echo(const std::vector<std::string>& args);
  void delayExec(const std::vector<std::string>& args);
  void setBgmVolume(const std::vector<std::string>& args);
  void startQuest(const std::vector<std::string>& args);
  void setStage(const std::vector<std::string>& args);
  void addItem(const std::vector<std::string>& args);
  void removeItem(const std::vector<std::string>& args);
  void equip(const std::vector<std::string>& args);
  void unequip(const std::vector<std::string>& args);
  void addGold(const std::vector<std::string>& args);
  void removeGold(const std::vector<std::string>& args);
  void addSkill(const std::vector<std::string>& args);
  void removeSkill(const std::vector<std::string>& args);
  void updateDialogueTree(const std::vector<std::string>& args);
  void clearDialogueTree(const std::vector<std::string>& args);
  void joinPlayerParty(const std::vector<std::string>& args);
  void leavePlayerParty(const std::vector<std::string>& args);
  void partyMemberWait(const std::vector<std::string>& args);
  void partyMemberWaitAt(const std::vector<std::string>& args);
  void partyMemberFollow(const std::vector<std::string>& args);
  void dinnerGuest(const std::vector<std::string>& args);
  void trade(const std::vector<std::string>& args);
  void kill(const std::vector<std::string>& args);
  void interact(const std::vector<std::string>& args);
  void narrate(const std::vector<std::string>& args);
  void rest(const std::vector<std::string>& args);
  void rentRoomCheckIn(const std::vector<std::string>& args);
  void rentRoomCheckOut(const std::vector<std::string>& args);
  void beginBossFight(const std::vector<std::string>& args);
  void endBossFight(const std::vector<std::string>& args);
  void setInGameTime(const std::vector<std::string>& args);
  void loadGameMap(const std::vector<std::string>& args);
  void moveToPos(const std::vector<std::string>& args);
  void setPos(const std::vector<std::string>& args);
  void retainBodyIfKilled(const std::vector<std::string>& args);
  void resurrect(const std::vector<std::string>& args);
  void setFlag(const std::vector<std::string>& args);
  void addFlag(const std::vector<std::string>& args);
  void checkFlag(const std::vector<std::string>& args);
  void markDaily(const std::vector<std::string>& args);
  void addFriendship(const std::vector<std::string>& args);
  void homeBed(const std::vector<std::string>& args);
  void homeStorage(const std::vector<std::string>& args);
  void cook(const std::vector<std::string>& args);
  void homeMusic(const std::vector<std::string>& args);
  void goHome(const std::vector<std::string>& args);

  int _sessionId{};  // see cancelDelayedCmds()
  bool _success{};
  bool _isCheckFailed{};
  std::string _errMsg;
};

}  // namespace requiem

#endif  // REQUIEM_UI_CONSOLE_COMMAND_HANDLER_H_
