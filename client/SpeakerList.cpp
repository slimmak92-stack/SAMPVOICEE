/*
    This is a SampVoice project file
    Developer: CyberMor <cyber.mor.2020@gmail.ru>

    See more here https://github.com/CyberMor/sampvoice

    Copyright (c) Daniel (CyberMor) 2020 All rights reserved
*/

#include "SpeakerList.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <algorithm>

#include <game/CPed.h>
#include <game/CSprite.h>
#include <game/CCamera.h>
#include <util/ImGuiUtil.h>
#include <util/GameUtil.h>
#include <util/Logger.h>
#include <util/Render.h>

#include "PluginConfig.h"

// exported by Plugin.cpp (declared here: Plugin.h pulls WinSock2.h after windows.h)
extern "C" int SvGetMicState();
extern "C" int SvGetChannelName(char* buffer, int size);

namespace {

// Same microphone glyph as the MicroIcon (capsule + holder + stem), centered at (cx, cy), size S
void DrawMicGlyph(ImDrawList* const dl, const float cx, const float cy, const float S, const ImU32 col, const bool slash = false)
{
    const float th = (std::max)(1.f, 0.085f * S);

    dl->AddRectFilled(ImVec2(cx - 0.17f * S, cy - 0.44f * S), ImVec2(cx + 0.17f * S, cy + 0.08f * S), col, 0.17f * S);
    dl->AddLine(ImVec2(cx - 0.29f * S, cy - 0.08f * S), ImVec2(cx - 0.29f * S, cy + 0.02f * S), col, th);
    dl->AddLine(ImVec2(cx + 0.29f * S, cy - 0.08f * S), ImVec2(cx + 0.29f * S, cy + 0.02f * S), col, th);
    dl->PathArcTo(ImVec2(cx, cy + 0.02f * S), 0.29f * S, 0.f, 3.14159265f, 16);
    dl->PathStroke(col, false, th);
    dl->AddLine(ImVec2(cx, cy + 0.31f * S), ImVec2(cx, cy + 0.43f * S), col, th);
    dl->AddLine(ImVec2(cx - 0.15f * S, cy + 0.43f * S), ImVec2(cx + 0.15f * S, cy + 0.43f * S), col, th);

    if (slash)
        dl->AddLine(ImVec2(cx - 0.36f * S, cy - 0.40f * S), ImVec2(cx + 0.36f * S, cy + 0.40f * S), col, th);
}

ImU32 Rgba(const int r, const int g, const int b, const float a)
{
    return IM_COL32(r, g, b, static_cast<int>(255.f * std::clamp(a, 0.f, 1.f)));
}

ImU32 FromD3d(const D3DCOLOR c, const float a)
{
    return Rgba(static_cast<int>((c >> 16) & 0xff), static_cast<int>((c >> 8) & 0xff), static_cast<int>(c & 0xff), a);
}

}

bool SpeakerList::Init(IDirect3DDevice9* const pDevice, const AddressesBase& addrBase,
    const Resource& rSpeakerIcon, const Resource& rSpeakerFont) noexcept
{
    if (pDevice == nullptr)
        return false;

    if (SpeakerList::initStatus || !ImGuiUtil::IsInited())
        return false;

    try
    {
        SpeakerList::tSpeakerIcon = MakeTexture(pDevice, rSpeakerIcon);
    }
    catch (const std::exception& exception)
    {
        Logger::LogToFile("[sv:err:speakerlist:init] : failed to create speaker icon");
        SpeakerList::tSpeakerIcon.reset();
        return false;
    }

    Memory::ScopeExit iconResetScope { [] { SpeakerList::tSpeakerIcon.reset(); } };

    {
        float varFontSize { 0.f };

        if (!Render::ConvertBaseYValueToScreenYValue(kBaseFontSize, varFontSize))
        {
            Logger::LogToFile("[sv:err:speakerlist:init] : failed to convert font size");
            return false;
        }

        SpeakerList::pSpeakerFont = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(rSpeakerFont.GetDataPtr(),
            rSpeakerFont.GetDataSize(), varFontSize, nullptr, ImGui::GetIO().Fonts->GetGlyphRangesCyrillic());

        if (SpeakerList::pSpeakerFont == nullptr)
        {
            Logger::LogToFile("[sv:err:speakerlist:init] : failed to create speaker font");
            return false;
        }
    }

    if (!PluginConfig::IsSpeakerLoaded())
    {
        PluginConfig::SetSpeakerLoaded(true);
        SpeakerList::ResetConfigs();
    }

    iconResetScope.Release();

    SpeakerList::initStatus = true;
    SpeakerList::SyncConfigs();

    return true;
}

void SpeakerList::Free() noexcept
{
    if (!SpeakerList::initStatus)
        return;

    SpeakerList::tSpeakerIcon.reset();
    delete SpeakerList::pSpeakerFont;

    SpeakerList::initStatus = false;
}

void SpeakerList::Show() noexcept
{
    SpeakerList::showStatus = true;
}

bool SpeakerList::IsShowed() noexcept
{
    return SpeakerList::showStatus;
}

void SpeakerList::Hide() noexcept
{
    SpeakerList::showStatus = false;
}

void SpeakerList::RenderClassic()
{

    const auto pNetGame = SAMP::pNetGame();
    if (pNetGame == nullptr) return;

    const auto pPlayerPool = pNetGame->GetPlayerPool();
    if (pPlayerPool == nullptr) return;

    float vLeftIndent { 0.f }, vScrWidth { 0.f }, vScrHeight { 0.f };

    if (!Render::ConvertBaseXValueToScreenXValue(kBaseLeftIndent, vLeftIndent)) return;
    if (!Render::GetScreenSize(vScrWidth, vScrHeight)) return;

    if (!ImGuiUtil::BeginRender()) return;

    const ImVec2 vWindowPadding { 4, 8 };
    const ImVec2 vFramePadding { 4, 8 };
    const ImVec2 vItemPadding { 4, 8 };

    ImGui::PushFont(SpeakerList::pSpeakerFont);

    const float vWidth = vScrWidth / 2.f - vLeftIndent;
    const float vHeight = 2.f * vWindowPadding.y + (kBaseLinesCount *
        (ImGui::GetTextLineHeight() + vFramePadding.y));

    const float vIconWidth = ImGui::GetTextLineHeight() + 5.f;
    const float vNickWidth = 0.2f * (vWidth - vIconWidth);
    const float vStreamsWidth = 0.8f * (vWidth - vIconWidth);

    const float vPosX = vLeftIndent;
    const float vPosY = (vScrHeight - vHeight) / 2.f;

    ImGui::SetNextWindowPos({ vPosX, vPosY });
    ImGui::SetNextWindowSize({ vWidth, vHeight });

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, vFramePadding);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, vWindowPadding);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, vItemPadding);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, vItemPadding);

    if (ImGui::Begin("speakerListWindow", nullptr,
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoInputs))
    {
        ImGui::Columns(3, nullptr, false);

        ImGui::SetColumnWidth(0, vIconWidth);
        ImGui::SetColumnWidth(1, vNickWidth);
        ImGui::SetColumnWidth(2, vStreamsWidth);

        ImGui::SetColumnOffset(0, vWindowPadding.x);
        ImGui::SetColumnOffset(1, vWindowPadding.x + vIconWidth + vFramePadding.x);
        ImGui::SetColumnOffset(2, vWindowPadding.x + vIconWidth + vFramePadding.x + vNickWidth + vFramePadding.x);

        int curTextLine { 0 };

        for (WORD playerId { 0 }; playerId < MAX_PLAYERS; ++playerId)
        {
            if (curTextLine >= kBaseLinesCount) break;

            if (const auto playerName = pPlayerPool->GetName(playerId); playerName != nullptr)
            {
                if (!SpeakerList::playerStreams[playerId].empty())
                {
                    for (const auto& playerStream : SpeakerList::playerStreams[playerId])
                    {
                        if (playerStream.second.GetType() == StreamType::LocalStreamAtPlayer)
                        {
                            if (GameUtil::IsPlayerVisible(playerId))
                            {
                                if (const auto pPlayer = pPlayerPool->GetPlayer(playerId); pPlayer != nullptr)
                                {
                                    if (const auto pPlayerPed = pPlayer->m_pPed; pPlayerPed != nullptr)
                                    {
                                        if (const auto pGamePed = pPlayerPed->m_pGamePed; pGamePed != nullptr)
                                        {
                                            const float distanceToCamera = (TheCamera.GetPosition() - pGamePed->GetPosition()).Magnitude();

                                            float vSpeakerIconSize { 0.f };

                                            if (Render::ConvertBaseYValueToScreenYValue(kBaseIconSize, vSpeakerIconSize))
                                            {
                                                vSpeakerIconSize *= PluginConfig::GetSpeakerIconScale();
                                                vSpeakerIconSize *= 5.f / distanceToCamera;

                                                float width, height;
                                                RwV3d playerPos, screenPos;

                                                pGamePed->GetBonePosition(playerPos, 1, false);
                                                playerPos.z += 1.f;

                                                if (CSprite::CalcScreenCoors(playerPos, &screenPos, &width, &height, true, true))
                                                {
                                                    screenPos.x -= vSpeakerIconSize / 2.f;
                                                    screenPos.y -= vSpeakerIconSize / 2.f;

                                                    const float addX = PluginConfig::GetSpeakerIconOffsetX() * 5.f / distanceToCamera;
                                                    const float addY = PluginConfig::GetSpeakerIconOffsetY() * 5.f / distanceToCamera;

                                                    SpeakerList::tSpeakerIcon->Draw(screenPos.x + addX, screenPos.y + addY,
                                                        vSpeakerIconSize, vSpeakerIconSize, -1, 0.f);
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            break;
                        }
                    }

                    ImGui::PushID(playerId);

                    const auto alphaLevel = static_cast<DWORD>((1.f - static_cast<float>(curTextLine) /
                        static_cast<float>(kBaseLinesCount)) * 255.f) << 24;

                    const auto color = ImGui::ColorConvertU32ToFloat4(0x00ffffff | alphaLevel);

                    ImGui::Image(SpeakerList::tSpeakerIcon->GetTexture(), { ImGui::GetTextLineHeight(),
                        ImGui::GetTextLineHeight() }, { 0, 0 }, { 1, 1 }, color);

                    ImGui::NextColumn();

                    ImGui::TextColored(color, "%s (%hu)", playerName, playerId);

                    ImGui::NextColumn();

                    for (const auto& streamInfo : SpeakerList::playerStreams[playerId])
                    {
                        if (streamInfo.second.GetColor() == NULL)
                            continue;

                        ImGui::PushID(&streamInfo);

                        const auto streamColor = ImGui::ColorConvertU32ToFloat4((streamInfo.second.GetColor() & 0x00ffffff) | alphaLevel);

                        ImGui::TextColored(streamColor, "[%s]", streamInfo.second.GetName().c_str());

                        ImGui::SameLine();
                        ImGui::PopID();
                    }

                    ImGui::NextColumn();
                    ImGui::PopID();

                    ++curTextLine;
                }
            }
        }

        ImGui::End();
    }

    ImGui::PopStyleVar(4);
    ImGui::PopFont();

    ImGuiUtil::EndRender();
}

void SpeakerList::Render()
{
    if (!SpeakerList::initStatus || !SpeakerList::showStatus)
        return;

    if (PluginConfig::GetHud().style == 1)
        SpeakerList::RenderClassic();
    else
        SpeakerList::RenderModern();
}

void SpeakerList::RenderModern()
{
    const auto pNetGame = SAMP::pNetGame();
    if (pNetGame == nullptr) return;

    const auto pPlayerPool = pNetGame->GetPlayerPool();
    if (pPlayerPool == nullptr) return;

    const VoiceHudConfig& hud = PluginConfig::GetHud();

    float vScrWidth { 0.f }, vScrHeight { 0.f };
    if (!Render::GetScreenSize(vScrWidth, vScrHeight)) return;

    const DWORD now = GetTickCount();

    // --- own microphone state (same bits as SvGetMicState in Plugin.cpp) ---
    const int micState = SvGetMicState();
    const bool talking = (micState & 4) != 0;
    const bool serverMuted = (micState & 2) != 0;
    const bool micOff = (micState & 1) == 0;
    const bool noMic = (micState & 8) == 0;

    static float talkLevel { 0.f };
    talkLevel += ((talking ? 1.f : 0.f) - talkLevel) * 0.25f;

    char channelName[64] { 0 };
    if (hud.pillChannel) SvGetChannelName(channelName, sizeof(channelName));

    // --- collect rows ---
    struct Row
    {
        WORD id;
        bool self;
        bool active;
        float alpha;
        float distance;
        std::string name;
        std::vector<Tag> tags;
        D3DCOLOR dot;
    };

    std::vector<Row> rows;
    rows.reserve(16);

    const float linger = static_cast<float>(hud.lingerMs);

    for (WORD playerId { 0 }; playerId < MAX_PLAYERS; ++playerId)
    {
        const auto playerName = pPlayerPool->GetName(playerId);
        if (playerName == nullptr) continue;

        Row row { playerId, false, false, 1.f, -1.f, playerName, {}, 0 };

        if (!SpeakerList::playerStreams[playerId].empty())
        {
            row.active = true;

            for (const auto& stream : SpeakerList::playerStreams[playerId])
            {
                if (row.dot == 0 && stream.second.GetColor() != NULL)
                    row.dot = stream.second.GetColor();

                if (stream.second.GetColor() == NULL) continue;

                row.tags.push_back({ stream.second.GetColor(), stream.second.GetName() });
            }

            SpeakerList::lastTags[playerId] = row.tags;
            SpeakerList::stopTicks[playerId] = 0;
        }
        else if (SpeakerList::stopTicks[playerId] != 0 && linger > 0.f &&
                 static_cast<float>(now - SpeakerList::stopTicks[playerId]) < linger)
        {
            const float age = static_cast<float>(now - SpeakerList::stopTicks[playerId]) / linger;

            row.tags = SpeakerList::lastTags[playerId];
            row.alpha = age < 0.5f ? 1.f : 1.f - (age - 0.5f) * 2.f;

            if (!row.tags.empty()) row.dot = row.tags.front().color;
        }
        else continue;

        // distance (only possible while the player is streamed in)
        if (hud.showDistance || hud.sortByDistance)
        {
            if (GameUtil::IsPlayerVisible(playerId))
            {
                if (const auto pPlayer = pPlayerPool->GetPlayer(playerId); pPlayer != nullptr && pPlayer->m_pPed != nullptr &&
                    pPlayer->m_pPed->m_pGamePed != nullptr)
                {
                    row.distance = (TheCamera.GetPosition() - pPlayer->m_pPed->m_pGamePed->GetPosition()).Magnitude();
                }
            }
        }

        rows.push_back(std::move(row));
    }

    if (hud.showSelf && (talking || talkLevel > 0.05f))
    {
        const char* selfName = pPlayerPool->GetLocalPlayerName();

        Row self { 0xffff, true, talking, talking ? 1.f : talkLevel, 0.f, selfName != nullptr ? selfName : "You", {}, 0 };
        if (channelName[0] != '\0') self.tags.push_back({ 0, channelName });

        rows.insert(rows.begin(), std::move(self));
    }

    if (hud.sortByDistance)
    {
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b)
        {
            if (a.self != b.self) return a.self;
            if (a.active != b.active) return a.active;
            const float da = a.distance < 0.f ? 1e9f : a.distance;
            const float db = b.distance < 0.f ? 1e9f : b.distance;
            return da < db;
        });
    }

    if (static_cast<int>(rows.size()) > hud.maxRows) rows.resize(hud.maxRows);

    const bool showPill = hud.pill && !(hud.pillHideIdle && !talking && !serverMuted && !micOff && !noMic);

    if (rows.empty() && !showPill) return;

    if (!ImGuiUtil::BeginRender()) return;

    ImGui::PushFont(SpeakerList::pSpeakerFont);

    ImDrawList* const dl = ImGui::GetOverlayDrawList();
    ImFont* const font = SpeakerList::pSpeakerFont;

    const float fs = font->FontSize * hud.scale;
    const float op = static_cast<float>(hud.opacity) / 100.f;
    const float t = static_cast<float>(now % 1000000u) / 1000.f;

    const auto textSize = [&](const char* s) { return font->CalcTextSizeA(fs, 4096.f, 0.f, s); };
    const auto text = [&](const float x, const float y, const ImU32 col, const char* s)
    {
        dl->AddText(font, fs, ImVec2(x + 1.f, y + 1.f), IM_COL32(0, 0, 0, static_cast<int>(((col >> 24) & 0xff) * 0.85f)), s);
        dl->AddText(font, fs, ImVec2(x, y), col, s);
    };

    float x = vScrWidth * static_cast<float>(hud.posX) / 100.f;
    float y = vScrHeight * static_cast<float>(hud.posY) / 100.f;

    // ---------------- status pill: [mic] TALKING [* Local] ----------------
    if (showPill)
    {
        const char* label = "READY";
        int lr = 190, lg = 190, lb = 190;
        int br = 120, bg = 120, bb = 120;

        if (talking)        { label = "TALKING"; lr = 90;  lg = 220; lb = 120; br = 60;  bg = 200; bb = 90;  }
        else if (serverMuted) { label = "MUTED";   lr = 255; lg = 90;  lb = 90;  br = 220; bg = 70;  bb = 70;  }
        else if (noMic)     { label = "NO MIC";  lr = 255; lg = 90;  lb = 90;  br = 220; bg = 70;  bb = 70;  }
        else if (micOff)    { label = "MIC OFF"; lr = 255; lg = 150; lb = 70;  br = 230; bg = 130; bb = 60;  }

        const float ph = fs * 2.5f;
        const float circle = ph - fs * 0.5f;
        const float labelW = textSize(label).x;
        const bool hasChannel = hud.pillChannel && channelName[0] != '\0';
        const float chW = hasChannel ? textSize(channelName).x : 0.f;
        const float innerH = ph - fs * 0.7f;
        const float innerW = hasChannel ? fs * 0.8f + fs * 0.9f + chW + fs * 0.6f : 0.f;

        const float pw = fs * 0.25f + circle + fs * 0.6f + labelW + (hasChannel ? fs * 0.6f + innerW : 0.f) + fs * 0.5f;

        const float glow = talking ? (0.35f + 0.25f * (0.5f + 0.5f * sinf(t * 7.f))) : 0.f;

        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + pw, y + ph), Rgba(10, 12, 14, 0.72f * op), ph * 0.5f);
        dl->AddRect(ImVec2(x, y), ImVec2(x + pw, y + ph), Rgba(br, bg, bb, (0.85f + glow * 0.15f) * op), ph * 0.5f, ImDrawCornerFlags_All, (std::max)(1.f, fs * 0.14f));

        float cx = x + fs * 0.25f + circle * 0.5f;
        const float cy = y + ph * 0.5f;

        dl->AddCircleFilled(ImVec2(cx, cy), circle * 0.5f, Rgba(br, bg, bb, (0.18f + glow) * op), 24);
        DrawMicGlyph(dl, cx, cy, circle * 0.78f, Rgba(lr, lg, lb, op), serverMuted || noMic || micOff);

        float tx = x + fs * 0.25f + circle + fs * 0.6f;
        text(tx, cy - textSize(label).y * 0.5f, Rgba(lr, lg, lb, op), label);

        if (hasChannel)
        {
            const float ix = tx + labelW + fs * 0.6f;
            const float iy = cy - innerH * 0.5f;

            dl->AddRectFilled(ImVec2(ix, iy), ImVec2(ix + innerW, iy + innerH), Rgba(90, 20, 24, 0.80f * op), innerH * 0.5f);
            dl->AddCircleFilled(ImVec2(ix + fs * 0.8f, cy), fs * 0.28f, Rgba(255, 40, 40, op), 14);
            text(ix + fs * 0.8f + fs * 0.9f, cy - textSize(channelName).y * 0.5f, Rgba(255, 255, 255, op), channelName);
        }

        y += ph + fs * 0.6f;
    }

    // ---------------- speaker rows ----------------
    const float rowH = fs * 1.65f;
    const float micSize = fs * 1.35f;

    for (const Row& row : rows)
    {
        const float a = row.alpha * op;
        const float cy = y + rowH * 0.5f;

        float cx = x + fs * 0.45f;

        // dot (stream color, red by default like the "Local" stream)
        const D3DCOLOR dotColor = (hud.streamColorDot && row.dot != 0) ? row.dot : 0x00ff2828;
        dl->AddCircleFilled(ImVec2(cx, cy), fs * 0.32f, FromD3d(dotColor, a), 14);

        cx += fs * 0.5f;

        // mic icon of those who are speaking right now (pulsing green), grey while the row lingers
        if (hud.showMic)
        {
            cx += micSize * 0.5f + fs * 0.15f;

            if (row.active)
            {
                const float pulse = 0.5f + 0.5f * sinf(t * 8.f + static_cast<float>(row.id));
                dl->AddCircleFilled(ImVec2(cx, cy), micSize * (0.60f + 0.10f * pulse), Rgba(70, 220, 110, (0.10f + 0.12f * pulse) * a), 20);
                DrawMicGlyph(dl, cx, cy, micSize, Rgba(90, 235, 130, a));
            }
            else
            {
                DrawMicGlyph(dl, cx, cy, micSize, Rgba(150, 150, 150, a * 0.8f));
            }

            cx += micSize * 0.5f + fs * 0.45f;
        }
        else cx += fs * 0.4f;

        // nickname (+ id)
        std::string nick = row.name;
        if (hud.showId && !row.self) nick += " (" + std::to_string(row.id) + ")";

        const float nickY = cy - textSize(nick.c_str()).y * 0.5f;
        text(cx, nickY, row.self ? Rgba(150, 230, 170, a) : Rgba(255, 255, 255, a), nick.c_str());
        cx += textSize(nick.c_str()).x + fs * 0.6f;

        // [Channel] tags
        for (const Tag& tag : row.tags)
        {
            const std::string label = "[" + tag.name + "]";
            text(cx, cy - textSize(label.c_str()).y * 0.5f, Rgba(215, 215, 215, a), label.c_str());
            cx += textSize(label.c_str()).x + fs * 0.4f;
        }

        // distance
        if (hud.showDistance && row.distance >= 0.f && !row.self)
        {
            char buf[24];
            std::snprintf(buf, sizeof(buf), "%.0fm", row.distance);
            text(cx + fs * 0.2f, cy - textSize(buf).y * 0.5f, Rgba(170, 170, 170, a * 0.9f), buf);
        }

        y += rowH;
    }

    // ---------------- icon above the head of players that are speaking to you ----------------
    if (hud.overheadIcon != 2)
    {
        for (WORD playerId { 0 }; playerId < MAX_PLAYERS; ++playerId)
        {
            bool localStream = false;

            for (const auto& playerStream : SpeakerList::playerStreams[playerId])
            {
                if (playerStream.second.GetType() == StreamType::LocalStreamAtPlayer) { localStream = true; break; }
            }

            if (!localStream || !GameUtil::IsPlayerVisible(playerId)) continue;

            const auto pPlayer = pPlayerPool->GetPlayer(playerId);
            if (pPlayer == nullptr || pPlayer->m_pPed == nullptr || pPlayer->m_pPed->m_pGamePed == nullptr) continue;

            const auto pGamePed = pPlayer->m_pPed->m_pGamePed;
            const float distanceToCamera = (TheCamera.GetPosition() - pGamePed->GetPosition()).Magnitude();
            if (distanceToCamera < 0.5f) continue;

            float vIconSize { 0.f };
            if (!Render::ConvertBaseYValueToScreenYValue(kBaseIconSize, vIconSize)) continue;

            vIconSize *= PluginConfig::GetSpeakerIconScale() * 5.f / distanceToCamera;

            float width, height;
            RwV3d playerPos, screenPos;

            pGamePed->GetBonePosition(playerPos, 1, false);
            playerPos.z += 1.f;

            if (!CSprite::CalcScreenCoors(playerPos, &screenPos, &width, &height, true, true)) continue;

            const float addX = PluginConfig::GetSpeakerIconOffsetX() * 5.f / distanceToCamera;
            const float addY = PluginConfig::GetSpeakerIconOffsetY() * 5.f / distanceToCamera;

            if (hud.overheadIcon == 1)
            {
                const float cx = screenPos.x + addX;
                const float cy = screenPos.y + addY;
                const float pulse = 0.5f + 0.5f * sinf(t * 8.f + static_cast<float>(playerId));

                dl->AddCircleFilled(ImVec2(cx, cy), vIconSize * 0.55f, Rgba(0, 0, 0, 0.55f * op), 20);
                dl->AddCircle(ImVec2(cx, cy), vIconSize * (0.55f + 0.08f * pulse), Rgba(80, 230, 120, (0.9f - 0.4f * pulse) * op), 20, (std::max)(1.f, vIconSize * 0.06f));
                DrawMicGlyph(dl, cx, cy, vIconSize * 0.8f, Rgba(90, 235, 130, op));
            }
            else
            {
                SpeakerList::tSpeakerIcon->Draw(screenPos.x - vIconSize / 2.f + addX, screenPos.y - vIconSize / 2.f + addY,
                    vIconSize, vIconSize, -1, 0.f);
            }
        }
    }

    ImGui::PopFont();

    ImGuiUtil::EndRender();
}

int SpeakerList::GetSpeakerIconOffsetX() noexcept
{
    return PluginConfig::GetSpeakerIconOffsetX();
}

int SpeakerList::GetSpeakerIconOffsetY() noexcept
{
    return PluginConfig::GetSpeakerIconOffsetY();
}

float SpeakerList::GetSpeakerIconScale() noexcept
{
    return PluginConfig::GetSpeakerIconScale();
}

void SpeakerList::SetSpeakerIconOffsetX(const int speakerIconOffsetX) noexcept
{
    PluginConfig::SetSpeakerIconOffsetX(std::clamp(speakerIconOffsetX, -500, 500));
}

void SpeakerList::SetSpeakerIconOffsetY(const int speakerIconOffsetY) noexcept
{
    PluginConfig::SetSpeakerIconOffsetY(std::clamp(speakerIconOffsetY, -500, 500));
}

void SpeakerList::SetSpeakerIconScale(const float speakerIconScale) noexcept
{
    PluginConfig::SetSpeakerIconScale(std::clamp(speakerIconScale, 0.2f, 2.f));
}

void SpeakerList::SyncConfigs() noexcept
{
    SpeakerList::SetSpeakerIconOffsetX(PluginConfig::GetSpeakerIconOffsetX());
    SpeakerList::SetSpeakerIconOffsetY(PluginConfig::GetSpeakerIconOffsetY());
    SpeakerList::SetSpeakerIconScale(PluginConfig::GetSpeakerIconScale());
}

void SpeakerList::ResetConfigs() noexcept
{
    PluginConfig::SetSpeakerIconOffsetX(PluginConfig::kDefValSpeakerIconOffsetX);
    PluginConfig::SetSpeakerIconOffsetY(PluginConfig::kDefValSpeakerIconOffsetY);
    PluginConfig::SetSpeakerIconScale(PluginConfig::kDefValSpeakerIconScale);
    PluginConfig::ResetHud();
}

void SpeakerList::OnSpeakerPlay(const Stream& stream, const WORD speaker) noexcept
{
    if (speaker != std::clamp<WORD>(speaker, 0, MAX_PLAYERS - 1))
        return;

    SpeakerList::playerStreams[speaker][(Stream*)(&stream)] = stream.GetInfo();
}

void SpeakerList::OnSpeakerStop(const Stream& stream, const WORD speaker) noexcept
{
    if (speaker != std::clamp<WORD>(speaker, 0, MAX_PLAYERS - 1))
        return;

    SpeakerList::playerStreams[speaker].erase((Stream*)(&stream));

    if (SpeakerList::playerStreams[speaker].empty())
        SpeakerList::stopTicks[speaker] = GetTickCount();
}

bool SpeakerList::initStatus { false };
bool SpeakerList::showStatus { false };

ImFont* SpeakerList::pSpeakerFont { nullptr };
TexturePtr SpeakerList::tSpeakerIcon { nullptr };

std::array<std::unordered_map<Stream*, StreamInfo>, MAX_PLAYERS> SpeakerList::playerStreams;
std::array<std::vector<SpeakerList::Tag>, MAX_PLAYERS> SpeakerList::lastTags;
std::array<DWORD, MAX_PLAYERS> SpeakerList::stopTicks;
