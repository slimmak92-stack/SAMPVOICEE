/*
    Example gamemode for sampvoice_ext.inc

    Keys (hold to talk):   V whisper   B local   N shout   R radio   C phone call
    Commands:              /radio <freq|0>   /call <id>   /hangup   /vmute <id> <seconds>   /vrange <meters>
*/

#include <a_samp>
#include <sampvoice>
#include <sampvoice_ext>

public OnVoiceTalkStart(playerid, channel)
{
    // channel is one of SVEXT_CH_WHISPER / LOCAL / SHOUT / RADIO / CALL
    if (channel == SVEXT_CH_RADIO)
        SendClientMessage(playerid, 0x40E070FF, "[Radio] transmitting...");

    return 1;
}

public OnVoiceTalkStop(playerid, channel)
{
    return 1;
}

public OnPlayerCommandText(playerid, cmdtext[])
{
    if (!strcmp(cmdtext, "/radio", true, 6))
    {
        new freq = strval(cmdtext[6]);

        if (SvExt_RadioSet(playerid, freq))
        {
            if (freq > 0) SendClientMessage(playerid, -1, "Radio on. Hold R to transmit.");
            else          SendClientMessage(playerid, -1, "Radio off.");
        }
        else SendClientMessage(playerid, -1, "Could not tune the radio (no voice plugin or no free frequency).");
        return 1;
    }

    if (!strcmp(cmdtext, "/call", true, 5))
    {
        new target = strval(cmdtext[5]);

        if (!IsPlayerConnected(target) || !SvExt_CallStart(playerid, target))
            SendClientMessage(playerid, -1, "Call failed.");
        else
        {
            SendClientMessage(playerid, -1, "Call started. Hold C to talk, /hangup to end.");
            SendClientMessage(target, -1, "Incoming call. Hold C to talk, /hangup to end.");
        }
        return 1;
    }

    if (!strcmp(cmdtext, "/hangup", true))
    {
        if (SvExt_CallEnd(playerid)) SendClientMessage(playerid, -1, "Call ended.");
        return 1;
    }

    if (!strcmp(cmdtext, "/vmute", true, 6) && IsPlayerAdmin(playerid))
    {
        new idx = 6, target = 0, seconds = 0;

        while (cmdtext[idx] == ' ') idx++;
        target = strval(cmdtext[idx]);
        while (cmdtext[idx] != ' ' && cmdtext[idx] != '\0') idx++;
        seconds = strval(cmdtext[idx]);

        if (IsPlayerConnected(target))
        {
            SvExt_MutePlayer(target, seconds);
            SendClientMessage(target, -1, "An admin muted your voice chat.");
        }
        return 1;
    }

    if (!strcmp(cmdtext, "/vrange", true, 7))
    {
        new Float:range = float(strval(cmdtext[7]));

        if (range >= 1.0 && range <= 100.0)
            SvExt_SetRange(playerid, SVEXT_CH_LOCAL, range);

        return 1;
    }

    return 0;
}

main() {}
