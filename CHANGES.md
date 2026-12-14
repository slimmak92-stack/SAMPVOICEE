# Mic icon hides under other scripts' UI
- Voice box no longer pops up on top of full screen script UIs (map, menus, wheels). A script holds the global atom
  SAMPVOICE_HIDE while its UI is open (see sv_hide.lua) and the icon hides; atom is ref counted so several scripts work together.
  GPSRADAR_BIGMAP_OPEN hides it too.

# Toggle talk + hunger.lua PNG mic icon
- New option "Toggle talk" (menu -> microphone tab): press the voice key once to start talking, press again to stop. No holding.
  Key repeat is ignored, real key release is ignored, typing in the chat box does not flip the mic, switching the option
  releases any open key. Saved in svconfig.bin (4th optional block, old files still load). Works with every server key.
- Mic icon is now a flat white glyph PNG in the same style as the hunger.lua icons (fivem_health / hunger / thirst):
  resources/micro_passive|active|muted.png replaced (your mic.png, 18x18).
- "Icon style" menu block removed (Style / Idle / Talking / Muted color / Equalizer bars / Fade when idle). The look is fixed:
  white icon, green when talking, red when muted. Old saved values are ignored.

# Linked tile = exact hunger.lua look
- While linked, voice box is drawn like hunger.lua DrawBox: diagonal gradient tile, liquid + 2 waves, full-color border,
  icon 0.44 with soft shadow. No glow, no outer shadow, no pulse, no idle fade (fade made it look "behind").
- Same pixel rect as the slot in sv_voice_link.txt (no 1.15 scaling).

# hunger.lua link
- Voice box follows the FiveM HUD (hunger.lua): same box size, sits in the first slot of the row, keeps vertical mode and
  auto-align. Lua keeps the slot free only while sampvoice.dll is loaded (atom SAMPVOICE_HUD_LINK) and writes the slot to
  moonloader/config/sv_voice_link.txt twice a second. File older than 3 s = no hunger.lua = normal position.
- Use the patched hunger.lua together with the new sampvoice.dll.

# Voice box + head icon (from Hud-Like-FiveM)
- Mic icon is now the speaking-head icon (resources/micro_*.png replaced, smoothed to 128x128).
- MicroIcon is now the FiveM-style voice box: rounded dark box, 2px border, liquid fill that follows your REAL mic level
  (Record::GetInputLevel), level number under the box, green glow + pulse while talking, red border + "--" when muted.
- Voice HUD pill / rows / over-head bubble use the same head icon (vector mic only as fallback).
- New export SvGetInputLevel() in Plugin.cpp.

# SampVoice 3.1 (patched) - Voice HUD + server extras

## Design polish pass
- New mic glyph: capsule with grille, U holder, stem and base, all strokes with round caps; crisp from 14 px up; outlined cross-out when muted.
- Status pill: soft drop shadow, top sheen, state-colored ring, pulsing halo while talking, channel chip with ring.
- Rows are capsules that hug their content, with shadow + hairline border, glow ring around the mic, and a 3-bar equalizer while speaking; 160 ms fade-in, fade-out after talking.
- Text snapped to whole pixels (no blurry font), smoother circles (20-32 segments).
- Overhead icon is now a speech bubble with a tail, ring and pulse.

## Client (client/SpeakerList.*, PluginConfig.*, PluginMenu.cpp)
- New "Modern" voice HUD (default), drawn after the look of the TALKING / Local overlay:
  - Status pill: green mic + TALKING / red MUTED, NO MIC, orange MIC OFF / grey READY, with the current
    channel name in a small red pill (e.g. "Local"). Optional: hide the pill while idle.
  - One row per player who is speaking to you: dot (stream color), animated green MIC ICON, nickname,
    [Channel] tags, optional (id) and distance in meters.
  - Rows linger for a moment after the player stops (fade out), you appear in the list while you talk,
    optional "nearest speaker first", max rows, opacity, scale and position in percent of the screen.
  - Mic icon (vector, no PNG needed) over the head of players speaking through a local stream
    (or the old speaker image, or off).
- "Classic list" style is still available (menu: Voice HUD -> HUD style).
- All of it is configurable in the plugin menu, first tab -> "Voice HUD". Settings are saved in a third optional
  block at the end of svconfig.bin; files from earlier builds still load (HUD uses defaults).
- tests/config_test.cpp covers the new block (round trip, old files, clamping of corrupt values).

## Server (server/sampvoice_ext.inc, pure Pawn - no plugin rebuild, protocol unchanged)
- Proximity channels per player: Whisper (V, 4 m) / Local (B, 20 m) / Shout (N, 50 m), named and colored so the HUD
  shows them.
- Radio frequencies: SvExt_RadioSet(playerid, freq) - same frequency = same channel, hold R to transmit.
- Private calls: SvExt_CallStart(a, b) / SvExt_CallEnd(playerid), hold C to talk.
- Timed mute: SvExt_MutePlayer(playerid, seconds) / SvExt_UnmutePlayer(playerid).
- SvExt_SetRange, SvExt_CountListeners, OnVoiceTalkStart / OnVoiceTalkStop callbacks.
- Hooks OnGameModeExit / OnPlayerConnect / OnPlayerDisconnect / OnPlayerActivationKey* automatically
  (your own callbacks are still called). Keys, ranges and colors can be overridden with #define before #include.
- server/sampvoice_ext_example.pwn shows the commands /radio /call /hangup /vmute /vrange.
- Checked with the open.mp pawncc 3.10.11 compiler: no errors / warnings.

Note: the Windows client was syntax-checked only (MinGW); build it with the GitHub workflow or Visual Studio.

# SampVoice 3.1 (patched) - Voice Lab update

Client only. Protocol and server plugin are unchanged (kVersion 11), nothing to update on the server.

- 9 new voice effects (14 in total): Giant, Chipmunk, Megaphone, Telephone, Echo, Cave (reverb), Alien,
  Underwater, and Custom pitch (free slider, -12 .. +12 semitones). The first five effects keep their
  index, so saved settings stay valid.
- Low cut filter (90 Hz): removes rumble, desk bumps and plosive thumps before the noise gate.
- Compressor (3:1, make-up gain): evens out loud and quiet speech, works together with auto gain.
- Live meters in the Microphone tab: input level and sent level (move while you talk or with "Check device").
- One-click presets: Clean voice, Noisy room, Streamer, Radio operator.
- Settings are saved in a second optional block at the end of svconfig.bin; files from earlier builds still load.
- tests/: unit tests for the DSP and the config file (g++ -std=c++17), see tests/README.txt.
- Processing order: low cut -> noise gate -> auto gain -> compressor -> effect -> limiter.

Note: the Windows client itself (Record / menu wiring) was not compiled by the author of this patch.
Build with the included GitHub workflow or Visual Studio.

# SampVoice 3.1 (patched)

Same protocol as stock 3.1 (kVersion 11) - works with the 3.1 server plugin in /server.
Not compiled by the author of the patch - build with the included GitHub workflow or Visual Studio.

- New mic icons (client/resources/micro_*.png, embedded at build time).
- Voice effect dropdown in the Microphone tab: Normal / Deep / High / Robot / Radio
  (client/VoiceDsp.h; also gentle noise gate + soft limiter). Saved in svconfig.bin
  (old config files still load).
- client.vcxproj: also searches the Windows 10 SDK (needed on GitHub runners).
- .github/workflows/build.yml: builds client -> bin/sampvoice.asi


## Mic overhaul (patched build)
- Mic icon is drawn in code (no PNGs): styles Filled / Outline / Minimal, idle / talking / muted colors,
  optional equalizer bars, optional "fade when idle" (all in Microphone tab -> Icon style).
- Noise gate with adaptive noise floor + hysteresis, adjustable threshold (Voice processing).
- Auto gain (slow AGC, max +12 dB) keeps the voice level even.
- Roger beep (two short tones) appended after the last frame when you release the key.
- Microphone auto-recover: unplug / replug / device switch is detected every 1.5 s and the capture is
  re-opened (the device you picked is remembered); retries Record::Init if no mic was present at connect.
- Exports for Lua scripts: SvGetMicState() and SvGetChannelName(char*, int).
- Settings are stored in an optional extension block at the end of svconfig.bin (old files still load).
