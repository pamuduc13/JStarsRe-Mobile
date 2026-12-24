#include "user_profile_bridge.h"

#include <cstdio>
#include <cstring>

#include "core/user_manager.h"
#include "core/user_settings.h"

namespace {

// Matches UserManager::CreateDefaultUsers()'s first entry -- the account real PS4 hardware
// and every other user-facing path here (sceUserServiceGetUserName's own fallback, the
// default player-1 slot) all agree is "the" user for a single-profile setup like this app's.
constexpr int32_t kPrimaryUserId = 1000;

} // namespace

int bachata_get_primary_username(char* out_buf, int out_buf_size) {
    if (out_buf == nullptr || out_buf_size <= 0) {
        return 1;
    }
    out_buf[0] = '\0';

    UserSettings.Load();
    const User* user = UserManagement.GetUserByID(kPrimaryUserId);
    if (user == nullptr) {
        return 1;
    }

    std::snprintf(out_buf, static_cast<size_t>(out_buf_size), "%s", user->user_name.c_str());
    return 0;
}

int bachata_set_primary_username(const char* new_name) {
    if (new_name == nullptr || new_name[0] == '\0') {
        return 1;
    }

    UserSettings.Load();
    if (UserManagement.GetUserByID(kPrimaryUserId) == nullptr) {
        return 1;
    }

    return UserManagement.RenameUser(kPrimaryUserId, new_name) ? 0 : 1;
}

int bachata_get_shadnet_account(char* npid_buf, int npid_buf_size, int* has_password) {
    if (npid_buf == nullptr || npid_buf_size <= 0) {
        return 1;
    }
    npid_buf[0] = '\0';
    if (has_password != nullptr) {
        *has_password = 0;
    }

    UserSettings.Load();
    const User* user = UserManagement.GetUserByID(kPrimaryUserId);
    if (user == nullptr) {
        return 1;
    }

    std::snprintf(npid_buf, static_cast<size_t>(npid_buf_size), "%s", user->shadnet_npid.c_str());
    if (has_password != nullptr) {
        *has_password = user->shadnet_password.empty() ? 0 : 1;
    }
    return 0;
}

int bachata_set_shadnet_account(const char* npid, const char* password) {
    if (npid == nullptr) {
        return 1;
    }

    UserSettings.Load();
    User* user = UserManagement.GetUserByID(kPrimaryUserId);
    if (user == nullptr) {
        return 1;
    }

    user->shadnet_npid = npid;
    if (user->shadnet_npid.empty()) {
        user->shadnet_password.clear();
        user->shadnet_token.clear();
        user->shadnet_enabled = false;
    } else {
        if (password != nullptr && password[0] != '\0') {
            user->shadnet_password = password;
        }
        user->shadnet_enabled = !user->shadnet_password.empty();
    }
    return UserSettings.Save() ? 0 : 1;
}
