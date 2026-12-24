# J-Project Re:+ — mobile port sources

`port/` holds the J-Project Re:+ runtime sources from the **v1.0.1re-b** release
(`J-Project-REplus-v1.0.1re-b-Source.zip`, `project/runtime/windows_port/`, GPL-2.0-or-later,
https://github.com/2ndstatus/JProjectRePlus/releases), without the Windows .NET launcher.
`UPSTREAM-*` are that project's README, LICENSE and LEGAL notice.

The sources were rewritten by `mobile/rewrite_guest_calls.py` so every guest <-> host
crossing goes through `mobile/jstars_guest.hpp`:

- `JStarsGuest::Cast<Fn>(address)(args...)` — call x86-64 game code. Direct call on x86-64
  hosts; on ARM64 it runs through FEXCore (`Core::Linker::CallGuestWithVectors`).
- `JStarsGuest::Address(&callback)` — address the game can jump to. On ARM64 a FEX HLE
  veneer (`Core::Linker::RegisterHostCallback`).

No game code or assets are included: players supply their own decrypted copy of
J-Stars Victory VS+ (PS4, CUSA01593 v01.02).
