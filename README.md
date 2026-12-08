# Player Skin Override (Bedrock / LeviLamina)
Experimental development build, not yet runtime verified. Targets Windows x64 Minecraft Bedrock 26.60 with LeviLamina client SDK 26.60.13.

## Installation (after a successful CI build)
Extract the PlayerSkinOverride folder into the instance's mods folder. Place a standard classic-arm 64x64 or 128x128 PNG at `mods/PlayerSkinOverride/skins/playerskin.png`. Restart Minecraft or reconnect. The uploaded skin is not included in this repository. No server-side component.

## Implementation
The initial native candidate intercepts ClientSkinSystem::applySkinToPlayer, skips the local player and any calls before local-player identity is known, and substitutes a freshly constructed classic skin from a cached Windows Imaging Component PNG decode. Missing or invalid input falls back to normal game behavior. No outgoing packets are modified. File changes are picked up on subsequent skin-application calls, not yet forced on existing players. 
   
## Required runtime tests / open work
- Host and guest, Alex fallback and custom skin, respawn, dimension transitions, reconnect, skin updates.
- Confirm local player never changes; no packet or gameplay changes.
- Check alternate asynchronous Persona skin application path; add targeted hook if necessary.
- Verify resource/geometry compatibility with Actions & Stuff, Smooth Moves, TACZ and shaders.
- Add explicit slim model selection, forced refresh for existing players and ModMenuBE after the core path is confirmed.
- Verify invalid/missing file, reload, memory lifetime, unload and performance.
- A successful compile does not prove gameplay compatibility. Do not treat an experimental artifact as a finished release.
