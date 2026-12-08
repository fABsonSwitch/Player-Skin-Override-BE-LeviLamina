# Player Skin Override (Bedrock / LeviLamina)
Experimental v0.3.0, Windows x64 Bedrock 26.60 with LeviLamina 26.60.13 client SDK. Place your own 64x64 or 128x128 PNG at mods/PlayerSkinOverride/skins/playerskin.png. No skin is bundled or transmitted.

## Live ModMenuBE settings
Enable Player Skin Override is a boolean setting, default ON, no restart required. The client tick polls for configuration and PNG changes at most every 250 ms; refreshes only actors with a changed/unapplied skin revision. Turning OFF requests the original unmodified player-list skin, not the local PNG. Missing or invalid PNG requests the same restore. Live refresh is required for enabling the mod; if the hook cannot be installed, the mod does not activate.

## Animation compatibility
No animation component, bone transform, render controller, equipment, or packet hook is edited directly. The skin apply hook creates a distinct client-only skin ID per remote UUID and revision; compatible standard same-width geometry/resource patch/animation metadata and cape data are retained. Custom Persona/nonstandard geometry or mismatched arm width uses standard classic/slim geometry, so custom model-specific animations can differ. Animated skin texture frames are not retained when replacing the PNG. The engine may still reset its animation state once during a necessary skin rebuild; no repeated rebuilding for unchanged revisions. Local player pointer, engine flag, UUID and known identity must all pass the remote-only guard.

## Validation outstanding
Portable identity and refresh policy tests are part of CI. Native compilation and multiplayer runtime testing are distinct. Verify host and guest, Alex fallback, local third person, rapid ON/OFF, restore, skin changes, respawn, dimension/reconnect, movement/sprint/jump/crouch/swim/attack, armour, held items, Actions & Stuff, Smooth Moves, TACZ, and long-session resource usage. A contaminated or absent player-list entry is skipped rather than guessing at the original. No guarantee that all resource packs or nonstandard skin models work until actual gameplay tests.
