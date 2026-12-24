#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Reads the primary (first, player-index-1) emulated PS4 user's display name -- the same
// name sceUserServiceGetUserName reports to games -- into out_buf. Loads the user database
// from disk (users.json under the app's UserDir) if it hasn't been loaded yet this process,
// creating the default "shadPS4" user on first run just like a real game boot would.
// Returns 0 on success, non-zero if out_buf/out_buf_size are invalid or no primary user exists.
int bachata_get_primary_username(char* out_buf, int out_buf_size);

// Renames the primary emulated PS4 user and persists it to users.json immediately, so the
// change is visible the next time any game (or this same function) reads it back -- no
// separate "save" step needed. Returns 0 on success, non-zero on failure (null/empty name,
// or no primary user exists yet).
int bachata_set_primary_username(const char* new_name);

// Reads the primary user's ShadNet (online) account: the Online ID into npid_buf, and
// whether a password is stored (never the password itself). Returns 0 on success.
int bachata_get_shadnet_account(char* npid_buf, int npid_buf_size, int* has_password);

// Stores the primary user's ShadNet Online ID and password in users.json, which the
// NP handler uses to sign in when online play is enabled. A null or empty password keeps
// the stored one, so the app can change the ID without asking for the password again.
// Passing an empty npid clears the account. Returns 0 on success.
int bachata_set_shadnet_account(const char* npid, const char* password);

#ifdef __cplusplus
}
#endif
