// The panel's online data (online_social.h) for the PS3 runner: offline for now, as nobk/panel/social.cpp of the PS2 base (this file's
// origin). SETTINGS, GRAPHICS, CONTROLLER and AWARDS work; FRIENDS / ONLINE come with the game's server.

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "host.hpp"
#include "sdk/online_social.h"

namespace rex::kernel::xam {
namespace {
std::mutex g_mutex;
SocialMe g_me;  // the signed-in player (panel_host: nobk::panel::set_player)
std::atomic<bool> g_active{false};
}  // namespace

void OnlineSocialPanelKeys() {}  // the runner's window sends F1 / F7 / the controller's buttons (panel_host.cpp)
bool OnlineSocialActive() { return g_active.load(); }
void OnlineSocialPoll() {}
SocialMe OnlineSocialMe() {
    std::lock_guard<std::mutex> l(g_mutex);
    return g_me;
}
std::vector<SocialFriend> OnlineSocialFriends() { return {}; }
void OnlineSocialSendInvite(const std::vector<std::string> &) {}
void OnlineSocialJoin(const std::string &) {}
void OnlineSocialAnswer(uint32_t, bool) {}
bool OnlineSocialHasHostSession() { return false; }
std::vector<SocialInvite> OnlineSocialPending() { return {}; }
void OnlineSocialAccept(uint32_t) {}
void OnlineSocialDecline(uint32_t) {}
bool OnlineSocialAvatar(const std::string &, std::vector<uint8_t> *) { return false; }
SocialServer OnlineSocialServer() { return {}; }
SocialStats OnlineSocialStats() { return {}; }
bool OnlineSocialInGame() { return false; }
std::vector<SocialNoticeLog> OnlineSocialNotices() { return {}; }
std::vector<SocialPartyMember> OnlineSocialParty() { return {}; }
std::vector<SocialPartyInvite> OnlineSocialPartyInvites() { return {}; }
void OnlineSocialPartyInvite(const std::string &) {}
void OnlineSocialPartyAnswer(uint32_t, bool) {}
void OnlineSocialPartyLeave() {}
void OnlineSocialPartyKick(const std::string &) {}
bool OnlineSocialPartyTab() { return false; }  // no party on the PS3

}  // namespace rex::kernel::xam

namespace nobk::panel {
void set_player(const std::string &name, const std::string &country) {
    std::lock_guard<std::mutex> l(rex::kernel::xam::g_mutex);
    rex::kernel::xam::g_me.name = name;
    rex::kernel::xam::g_me.country = country;
}
}  // namespace nobk::panel
