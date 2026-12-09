/*
    sampvoice_ext.inc - extra voice features on top of sampvoice.inc (pure Pawn, no plugin changes)

    Features
      * Proximity channels per player:  Whisper / Local / Shout (own range, own key, own color + name)
      * Radio frequencies:              SvExt_RadioSet(playerid, freq), only players on the same freq hear each other
      * Private calls:                  SvExt_CallStart(a, b) / SvExt_CallEnd(playerid)
      * Timed voice mute:               SvExt_MutePlayer(playerid, seconds) / SvExt_UnmutePlayer(playerid)
      * Range control:                  SvExt_SetRange(playerid, channel, Float:range)
      * Talk callbacks:                 OnVoiceTalkStart / OnVoiceTalkStop (channel + playerid)
      * Who hears me:                   SvExt_CountListeners(playerid)

    Usage
      #include <a_samp>
      #include <sampvoice>
      #include <sampvoice_ext>

    The include hooks OnGameModeInit, OnGameModeExit, OnPlayerConnect, OnPlayerDisconnect and
    OnPlayerActivationKey* by itself (ALS style), so nothing else has to be called.
    Everything below can be changed with #define *before* the #include.

    The client HUD shows the stream names / colors given here ("Whisper", "Local", "Shout", "Radio").
*/

#if defined _sampvoice_ext_included
    #endinput
#endif
#define _sampvoice_ext_included

#if !defined _sampvoice_included
    #error sampvoice_ext.inc needs sampvoice.inc, include <sampvoice> first
#endif

// ---------------------------------------------------------------- configuration

#if !defined SVEXT_MAX_PLAYERS
    #define SVEXT_MAX_PLAYERS       MAX_PLAYERS
#endif

// activation keys (virtual-key codes): B / V / N, radio on R
#if !defined SVEXT_KEY_LOCAL
    #define SVEXT_KEY_LOCAL         0x42
#endif
#if !defined SVEXT_KEY_WHISPER
    #define SVEXT_KEY_WHISPER       0x56
#endif
#if !defined SVEXT_KEY_SHOUT
    #define SVEXT_KEY_SHOUT         0x4E
#endif
#if !defined SVEXT_KEY_RADIO
    #define SVEXT_KEY_RADIO         0x52
#endif
#if !defined SVEXT_KEY_CALL
    #define SVEXT_KEY_CALL          0x43
#endif

// ranges in meters
#if !defined SVEXT_RANGE_WHISPER
    #define SVEXT_RANGE_WHISPER     4.0
#endif
#if !defined SVEXT_RANGE_LOCAL
    #define SVEXT_RANGE_LOCAL       20.0
#endif
#if !defined SVEXT_RANGE_SHOUT
    #define SVEXT_RANGE_SHOUT       50.0
#endif

// stream colors as 0xRRGGBBAA-style values used by sampvoice (alpha ignored by the client)
#if !defined SVEXT_COLOR_WHISPER
    #define SVEXT_COLOR_WHISPER     0x80b0ffff
#endif
#if !defined SVEXT_COLOR_LOCAL
    #define SVEXT_COLOR_LOCAL       0xff0000ff
#endif
#if !defined SVEXT_COLOR_SHOUT
    #define SVEXT_COLOR_SHOUT       0xffa000ff
#endif
#if !defined SVEXT_COLOR_RADIO
    #define SVEXT_COLOR_RADIO       0x40e070ff
#endif
#if !defined SVEXT_COLOR_CALL
    #define SVEXT_COLOR_CALL        0xc080ffff
#endif

#if !defined SVEXT_MAX_FREQUENCIES
    #define SVEXT_MAX_FREQUENCIES   64
#endif

#define SVEXT_MSG_COLOR             0xA0D0FFFF

// ---------------------------------------------------------------- types

// channel ids (plain numbers, so they can be compared and passed to callbacks freely)
#define SVEXT_CH_NONE               0
#define SVEXT_CH_WHISPER            1
#define SVEXT_CH_LOCAL              2
#define SVEXT_CH_SHOUT              3
#define SVEXT_CH_RADIO              4
#define SVEXT_CH_CALL               5

#define SVEXT_PROXIMITY_COUNT       3   // whisper, local, shout (indexes 0..2 = channel - 1)

// ---------------------------------------------------------------- state

static
    bool:gSvExtReady[SVEXT_MAX_PLAYERS],             // plugin + microphone present
    gSvExtProx[SVEXT_MAX_PLAYERS][SVEXT_PROXIMITY_COUNT],   // dynamic local streams (0 = none)
    gSvExtTalking[SVEXT_MAX_PLAYERS],                // SVEXT_CH_* the player is transmitting on
    gSvExtFreq[SVEXT_MAX_PLAYERS],                   // radio frequency (0 = off)
    gSvExtCallPeer[SVEXT_MAX_PLAYERS],               // call partner + 1 (0 = none)
    gSvExtCallStream[SVEXT_MAX_PLAYERS],             // shared stream of the call (0 = none)
    gSvExtMuteTimer[SVEXT_MAX_PLAYERS],              // timer id + 1 (0 = none)
    gSvExtRadioStream[SVEXT_MAX_FREQUENCIES],        // global stream per frequency slot
    gSvExtRadioFreq[SVEXT_MAX_FREQUENCIES],          // frequency of each slot (0 = free)
    gSvExtRadioUsers[SVEXT_MAX_FREQUENCIES];         // players on each slot

// ---------------------------------------------------------------- forwards

// channel = one of the SVEXT_CH_* ids
forward OnVoiceTalkStart(playerid, channel);
forward OnVoiceTalkStop(playerid, channel);
forward SvExt_TimedUnmute(playerid);

// ---------------------------------------------------------------- helpers

static stock SvExt_ProxRange(index)
{
    switch (index)
    {
        case 0: return _:SVEXT_RANGE_WHISPER;
        case 1: return _:SVEXT_RANGE_LOCAL;
    }
    return _:SVEXT_RANGE_SHOUT;
}

static stock SvExt_KeyToChannel(keyid)
{
    switch (keyid)
    {
        case SVEXT_KEY_WHISPER: return SVEXT_CH_WHISPER;
        case SVEXT_KEY_LOCAL:   return SVEXT_CH_LOCAL;
        case SVEXT_KEY_SHOUT:   return SVEXT_CH_SHOUT;
        case SVEXT_KEY_RADIO:   return SVEXT_CH_RADIO;
        case SVEXT_KEY_CALL:    return SVEXT_CH_CALL;
    }
    return SVEXT_CH_NONE;
}

static stock SvExt_RadioSlot(freq)
{
    if (freq <= 0) return -1;

    for (new i = 0; i < SVEXT_MAX_FREQUENCIES; i++)
        if (gSvExtRadioFreq[i] == freq) return i;

    return -1;
}

// the stream a player speaks into on a channel (0 = none)
static stock SvExt_StreamFor(playerid, channel)
{
    switch (channel)
    {
        case SVEXT_CH_WHISPER, SVEXT_CH_LOCAL, SVEXT_CH_SHOUT:
            return gSvExtProx[playerid][channel - 1];

        case SVEXT_CH_RADIO:
        {
            new slot = SvExt_RadioSlot(gSvExtFreq[playerid]);
            return (slot == -1) ? 0 : gSvExtRadioStream[slot];
        }

        case SVEXT_CH_CALL:
            return gSvExtCallStream[playerid];
    }
    return 0;
}

// ---------------------------------------------------------------- public API

// true when the player has the plugin and a microphone
stock SvExt_IsReady(playerid)
{
    if (playerid < 0 || playerid >= SVEXT_MAX_PLAYERS) return 0;
    return _:gSvExtReady[playerid];
}

// channel the player is transmitting on right now (SVEXT_CH_NONE when silent)
stock SvExt_GetTalkChannel(playerid)
{
    if (playerid < 0 || playerid >= SVEXT_MAX_PLAYERS) return SVEXT_CH_NONE;
    return gSvExtTalking[playerid];
}

// change the audible range of one proximity channel for one player (SVEXT_CH_WHISPER / LOCAL / SHOUT)
stock SvExt_SetRange(playerid, channel, Float:range)
{
    if (playerid < 0 || playerid >= SVEXT_MAX_PLAYERS) return 0;
    if (channel < SVEXT_CH_WHISPER || channel > SVEXT_CH_SHOUT) return 0;
    if (!gSvExtProx[playerid][channel - 1]) return 0;

    SvUpdateDistanceForLStream(gSvExtProx[playerid][channel - 1], range);
    return 1;
}

// ---- radio ------------------------------------------------------------------

// freq <= 0 switches the radio off. Returns 1 on success.
stock SvExt_RadioSet(playerid, freq)
{
    if (playerid < 0 || playerid >= SVEXT_MAX_PLAYERS || !gSvExtReady[playerid]) return 0;

    // leave the old frequency
    new old = SvExt_RadioSlot(gSvExtFreq[playerid]);
    if (old != -1)
    {
        SvDetachListenerFromStream(gSvExtRadioStream[old], playerid);
        SvDetachSpeakerFromStream(gSvExtRadioStream[old], playerid);

        if (--gSvExtRadioUsers[old] <= 0)
        {
            SvDeleteStream(gSvExtRadioStream[old]);
            gSvExtRadioStream[old] = 0;
            gSvExtRadioFreq[old] = 0;
            gSvExtRadioUsers[old] = 0;
        }
    }

    gSvExtFreq[playerid] = 0;

    if (freq <= 0) return 1;

    // join (and maybe create) the new one
    new slot = SvExt_RadioSlot(freq);
    if (slot == -1)
    {
        for (new i = 0; i < SVEXT_MAX_FREQUENCIES; i++)
            if (gSvExtRadioFreq[i] == 0) { slot = i; break; }

        if (slot == -1) return 0;

        new name[24];
        format(name, sizeof(name), "Radio %d", freq);

        gSvExtRadioStream[slot] = SvCreateGStream(SVEXT_COLOR_RADIO, name);
        if (!gSvExtRadioStream[slot]) return 0;

        gSvExtRadioFreq[slot] = freq;
        gSvExtRadioUsers[slot] = 0;
    }

    SvAttachListenerToStream(gSvExtRadioStream[slot], playerid);
    gSvExtRadioUsers[slot]++;
    gSvExtFreq[playerid] = freq;
    return 1;
}

stock SvExt_RadioGet(playerid)
{
    if (playerid < 0 || playerid >= SVEXT_MAX_PLAYERS) return 0;
    return gSvExtFreq[playerid];
}

// ---- private calls ----------------------------------------------------------

stock SvExt_CallEnd(playerid)
{
    if (playerid < 0 || playerid >= SVEXT_MAX_PLAYERS) return 0;
    if (!gSvExtCallStream[playerid]) return 0;

    new peer = gSvExtCallPeer[playerid] - 1;

    SvDeleteStream(gSvExtCallStream[playerid]);   // deleting detaches everybody

    gSvExtCallStream[playerid] = 0;
    gSvExtCallPeer[playerid] = 0;

    if (peer >= 0 && peer < SVEXT_MAX_PLAYERS)
    {
        gSvExtCallStream[peer] = 0;
        gSvExtCallPeer[peer] = 0;
        if (gSvExtTalking[peer] == SVEXT_CH_CALL) gSvExtTalking[peer] = SVEXT_CH_NONE;
    }

    if (gSvExtTalking[playerid] == SVEXT_CH_CALL) gSvExtTalking[playerid] = SVEXT_CH_NONE;
    return 1;
}

// both players can talk to each other with SVEXT_KEY_CALL held
stock SvExt_CallStart(a, b)
{
    if (a == b) return 0;
    if (a < 0 || a >= SVEXT_MAX_PLAYERS || b < 0 || b >= SVEXT_MAX_PLAYERS) return 0;
    if (!gSvExtReady[a] || !gSvExtReady[b]) return 0;

    SvExt_CallEnd(a);
    SvExt_CallEnd(b);

    new callName[8] = "Call";
    new stream = SvCreateGStream(SVEXT_COLOR_CALL, callName);
    if (!stream) return 0;

    SvAttachListenerToStream(stream, a);
    SvAttachListenerToStream(stream, b);

    gSvExtCallStream[a] = gSvExtCallStream[b] = stream;
    gSvExtCallPeer[a] = b + 1;
    gSvExtCallPeer[b] = a + 1;
    return 1;
}

stock SvExt_InCall(playerid)
{
    if (playerid < 0 || playerid >= SVEXT_MAX_PLAYERS) return -1;
    return gSvExtCallPeer[playerid] - 1;   // -1 when not in a call
}

// ---- mute -------------------------------------------------------------------

stock SvExt_UnmutePlayer(playerid)
{
    if (playerid < 0 || playerid >= SVEXT_MAX_PLAYERS) return 0;

    if (gSvExtMuteTimer[playerid])
    {
        KillTimer(gSvExtMuteTimer[playerid] - 1);
        gSvExtMuteTimer[playerid] = 0;
    }

    SvMutePlayerDisable(playerid);
    return 1;
}

// seconds <= 0 = mute until SvExt_UnmutePlayer
stock SvExt_MutePlayer(playerid, seconds = 0)
{
    if (playerid < 0 || playerid >= SVEXT_MAX_PLAYERS) return 0;

    if (gSvExtMuteTimer[playerid])
    {
        KillTimer(gSvExtMuteTimer[playerid] - 1);
        gSvExtMuteTimer[playerid] = 0;
    }

    SvMutePlayerEnable(playerid);

    if (seconds > 0)
        gSvExtMuteTimer[playerid] = SetTimerEx("SvExt_TimedUnmute", seconds * 1000, false, "i", playerid) + 1;

    return 1;
}

public SvExt_TimedUnmute(playerid)
{
    gSvExtMuteTimer[playerid] = 0;
    SvMutePlayerDisable(playerid);

    if (IsPlayerConnected(playerid))
        SendClientMessage(playerid, SVEXT_MSG_COLOR, "Your voice chat mute has expired.");
}

// ---- stats ------------------------------------------------------------------

// number of connected players that currently would hear the player's local channel
stock SvExt_CountListeners(playerid)
{
    if (playerid < 0 || playerid >= SVEXT_MAX_PLAYERS || !IsPlayerConnected(playerid)) return 0;

    new Float:x, Float:y, Float:z, Float:px, Float:py, Float:pz, count, channel = gSvExtTalking[playerid];
    if (channel == SVEXT_CH_NONE) channel = SVEXT_CH_LOCAL;

    if (channel > SVEXT_CH_SHOUT) return 0;

    new Float:range = Float:SvExt_ProxRange(channel - 1);
    GetPlayerPos(playerid, x, y, z);

    for (new i = 0; i < SVEXT_MAX_PLAYERS; i++)
    {
        if (i == playerid || !IsPlayerConnected(i)) continue;

        GetPlayerPos(i, px, py, pz);

        if (VectorSize(x - px, y - py, z - pz) <= range) count++;
    }
    return count;
}

// ---------------------------------------------------------------- internals

static stock SvExt_Setup(playerid)
{
    gSvExtReady[playerid] = false;
    gSvExtTalking[playerid] = SVEXT_CH_NONE;
    gSvExtFreq[playerid] = 0;
    gSvExtCallPeer[playerid] = 0;
    gSvExtCallStream[playerid] = 0;
    gSvExtMuteTimer[playerid] = 0;

    for (new i = 0; i < SVEXT_PROXIMITY_COUNT; i++)
        gSvExtProx[playerid][i] = 0;

    if (SvGetVersion(playerid) == SV_NULL)
    {
        SendClientMessage(playerid, SVEXT_MSG_COLOR, "Voice chat: the sampvoice plugin was not found. Install it to talk.");
        return 0;
    }

    if (SvHasMicro(playerid) == SV_FALSE)
    {
        SendClientMessage(playerid, SVEXT_MSG_COLOR, "Voice chat: no microphone found. You can still listen.");
    }

    new names[SVEXT_PROXIMITY_COUNT][8] = { "Whisper", "Local", "Shout" };
    new colors[SVEXT_PROXIMITY_COUNT] = { SVEXT_COLOR_WHISPER, SVEXT_COLOR_LOCAL, SVEXT_COLOR_SHOUT };

    for (new i = 0; i < SVEXT_PROXIMITY_COUNT; i++)
    {
        gSvExtProx[playerid][i] = SvCreateDLStreamAtPlayer(Float:SvExt_ProxRange(i), SV_INFINITY, playerid, colors[i], names[i]);

        if (!gSvExtProx[playerid][i])
        {
            SendClientMessage(playerid, SVEXT_MSG_COLOR, "Voice chat: could not create your voice channels.");
            return 0;
        }
    }

    SvAddKey(playerid, SVEXT_KEY_WHISPER);
    SvAddKey(playerid, SVEXT_KEY_LOCAL);
    SvAddKey(playerid, SVEXT_KEY_SHOUT);
    SvAddKey(playerid, SVEXT_KEY_RADIO);
    SvAddKey(playerid, SVEXT_KEY_CALL);

    gSvExtReady[playerid] = true;
    return 1;
}

static stock SvExt_Cleanup(playerid)
{
    if (gSvExtMuteTimer[playerid])
    {
        KillTimer(gSvExtMuteTimer[playerid] - 1);
        gSvExtMuteTimer[playerid] = 0;
    }

    SvExt_CallEnd(playerid);
    SvExt_RadioSet(playerid, 0);

    for (new i = 0; i < SVEXT_PROXIMITY_COUNT; i++)
    {
        if (gSvExtProx[playerid][i])
        {
            SvDeleteStream(gSvExtProx[playerid][i]);
            gSvExtProx[playerid][i] = 0;
        }
    }

    gSvExtReady[playerid] = false;
    gSvExtTalking[playerid] = SVEXT_CH_NONE;
}

// ---------------------------------------------------------------- activation keys

public SV_VOID:OnPlayerActivationKeyPress(SV_UINT:playerid, SV_UINT:keyid)
{
    new id = _:playerid, channel = SvExt_KeyToChannel(_:keyid);

    if (channel != SVEXT_CH_NONE && gSvExtReady[id])
    {
        new stream = SvExt_StreamFor(id, channel);

        if (stream)
        {
            // only one channel at a time: the newest key wins
            if (gSvExtTalking[id] != SVEXT_CH_NONE)
            {
                new previous = SvExt_StreamFor(id, gSvExtTalking[id]);
                if (previous) SvDetachSpeakerFromStream(previous, id);
                CallLocalFunction("OnVoiceTalkStop", "ii", id, gSvExtTalking[id]);
            }

            SvAttachSpeakerToStream(stream, id);
            gSvExtTalking[id] = channel;
            CallLocalFunction("OnVoiceTalkStart", "ii", id, channel);
        }
        else if (channel == SVEXT_CH_RADIO)
            SendClientMessage(id, SVEXT_MSG_COLOR, "Your radio is off.");
        else if (channel == SVEXT_CH_CALL)
            SendClientMessage(id, SVEXT_MSG_COLOR, "You are not in a call.");
    }

    #if defined SvExt_OnPlayerActKeyPress
        SvExt_OnPlayerActKeyPress(playerid, keyid);
    #endif
}
#if defined _ALS_OnSvActKeyPress
    #undef OnPlayerActivationKeyPress
#else
    #define _ALS_OnSvActKeyPress
#endif
#define OnPlayerActivationKeyPress SvExt_OnPlayerActKeyPress
#if defined SvExt_OnPlayerActKeyPress
    forward SV_VOID:SvExt_OnPlayerActKeyPress(SV_UINT:playerid, SV_UINT:keyid);
#endif

public SV_VOID:OnPlayerActivationKeyRelease(SV_UINT:playerid, SV_UINT:keyid)
{
    new id = _:playerid, channel = SvExt_KeyToChannel(_:keyid);

    if (channel != SVEXT_CH_NONE && gSvExtReady[id] && gSvExtTalking[id] == channel)
    {
        new stream = SvExt_StreamFor(id, channel);
        if (stream) SvDetachSpeakerFromStream(stream, id);

        gSvExtTalking[id] = SVEXT_CH_NONE;
        CallLocalFunction("OnVoiceTalkStop", "ii", id, channel);
    }

    #if defined SvExt_OnPlayerActKeyRelease
        SvExt_OnPlayerActKeyRelease(playerid, keyid);
    #endif
}
#if defined _ALS_OnSvActKeyRelease
    #undef OnPlayerActivationKeyRelease
#else
    #define _ALS_OnSvActKeyRelease
#endif
#define OnPlayerActivationKeyRelease SvExt_OnPlayerActKeyRelease
#if defined SvExt_OnPlayerActKeyRelease
    forward SV_VOID:SvExt_OnPlayerActKeyRelease(SV_UINT:playerid, SV_UINT:keyid);
#endif

// ---------------------------------------------------------------- connect / disconnect

public OnPlayerConnect(playerid)
{
    SvExt_Setup(playerid);

    #if defined SvExt_OnPlayerConnect
        return SvExt_OnPlayerConnect(playerid);
    #else
        return 1;
    #endif
}
#if defined _ALS_OnPlayerConnect
    #undef OnPlayerConnect
#else
    #define _ALS_OnPlayerConnect
#endif
#define OnPlayerConnect SvExt_OnPlayerConnect
#if defined SvExt_OnPlayerConnect
    forward SvExt_OnPlayerConnect(playerid);
#endif

public OnPlayerDisconnect(playerid, reason)
{
    // end the call of the other side too, then free everything of this player
    SvExt_Cleanup(playerid);

    #if defined SvExt_OnPlayerDisconnect
        return SvExt_OnPlayerDisconnect(playerid, reason);
    #else
        return 1;
    #endif
}
#if defined _ALS_OnPlayerDisconnect
    #undef OnPlayerDisconnect
#else
    #define _ALS_OnPlayerDisconnect
#endif
#define OnPlayerDisconnect SvExt_OnPlayerDisconnect
#if defined SvExt_OnPlayerDisconnect
    forward SvExt_OnPlayerDisconnect(playerid, reason);
#endif

public OnGameModeExit()
{
    for (new i = 0; i < SVEXT_MAX_FREQUENCIES; i++)
    {
        if (gSvExtRadioStream[i])
        {
            SvDeleteStream(gSvExtRadioStream[i]);
            gSvExtRadioStream[i] = 0;
            gSvExtRadioFreq[i] = 0;
            gSvExtRadioUsers[i] = 0;
        }
    }

    #if defined SvExt_OnGameModeExit
        return SvExt_OnGameModeExit();
    #else
        return 1;
    #endif
}
#if defined _ALS_OnGameModeExit
    #undef OnGameModeExit
#else
    #define _ALS_OnGameModeExit
#endif
#define OnGameModeExit SvExt_OnGameModeExit
#if defined SvExt_OnGameModeExit
    forward SvExt_OnGameModeExit();
#endif
