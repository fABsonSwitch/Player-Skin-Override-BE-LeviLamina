# Player Skin Override (Bedrock / LeviLamina)
Experimental v0.2.0. Windows x64 Minecraft Bedrock 26.60, client SDK 26.60.13.

Extract the PlayerSkinOverride folder into the instance's mods directory. Put your own 64x64 or 128x128 Minecraft skin PNG in mods/PlayerSkinOverride/skins/playerskin.png. The user's skin is not bundled. No server-side installation. ModMenuBE optional: enabled toggle and classic/slim model. File changes and settings are polled at most once per second; the tick refresh candidate reapplies remote skins using the unmodified player list.

## Hard local-player exclusion
Both the application hook and tick refresh check the current local player pointer, engine local-player flag, UUID equality and valid UUIDs. Missing or ambiguous local identity fails closed. No own-skin setting and no outgoing packet modification. Portable policy test exhaustively covers all boolean combinations. Runtime behavior remains unverified.

## Required in-game tests
Host and guest, Alex fallback, custom skin, local player in third person, respawn, dimension changes, reconnect, PNG replacement, disable/restore, missing and invalid PNG, Actions & Stuff/Smooth Moves/TACZ, resource lifetime, performance. A successful Windows build verifies compilation only. If the refresh hook is unavailable the application hook remains the fallback; existing players may require reconnect. If the engine bypasses the application path an additional hook may be necessary. Do not treat this as a finished runtime-verified release.
