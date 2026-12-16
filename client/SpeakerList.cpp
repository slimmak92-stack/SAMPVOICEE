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
#include <cstdint>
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
#include "MicroIcon.h"

namespace
{
    // Player names come from samp.dll through version dependent function addresses. When such a call returns
    // a wrong or dangling pointer, ImGui used to print raw process memory (long unreadable text dumps that
    // filled the screen while talking). Copy the name out with a hard limit and accept only a valid SA-MP nickname
    // (1-24 chars from 0-9 a-z A-Z [ ] ( ) $ @ . _ =), otherwise return an empty string.
    bool ReadRawName(const char* const src, char (&buf)[25]) noexcept
    {
        buf[0] = '\0';

        if (reinterpret_cast<std::uintptr_t>(src) < 0x10000u)
            return false;

        __try
        {
            for (int i = 0; i < 25; ++i)
            {
                const char c = src[i];
                buf[i] = c;
                if (c == '\0') return i > 0;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }

        return false; // no terminator within 24 chars -> not a nickname
    }

    std::string SafeName(const char* const src) noexcept
    {
        char buf[25] {};

        if (!ReadRawName(src, buf))
            return {};

        for (const char* c = buf; *c != '\0'; ++c)
        {
            const bool ok = (*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
                            *c == '[' || *c == ']' || *c == '(' || *c == ')' || *c == '$' || *c == '@' ||
                            *c == '.' || *c == '_' || *c == '=';
            if (!ok) return {};
        }

        return std::string(buf);
    }
}

// exported by Plugin.cpp (declared here: Plugin.h pulls WinSock2.h after windows.h)
extern "C" int SvGetMicState();
extern "C" int SvGetChannelName(char* buffer, int size);

namespace {

// ImGui's own rounded rectangles use only ~3 segments per corner, which makes big radii (pill ends) look boxed.
// These build a true stadium/capsule outline from smooth arcs instead. Works horizontal or vertical.
void CapsulePath(ImDrawList* const dl, const float x0, const float y0, const float x1, const float y1)
{
    const float w = x1 - x0, h = y1 - y0;
    const float r = (std::min)(w, h) * 0.5f;
    const int seg = std::clamp(static_cast<int>(r * 0.9f) + 14, 16, 48);
    const float pi = 3.14159265f;

    if (w >= h)
    {
        const float cy = y0 + r;
        dl->PathArcTo(ImVec2(x0 + r, cy), r, pi * 0.5f, pi * 1.5f, seg);      // left cap: bottom -> left -> top
        dl->PathArcTo(ImVec2(x1 - r, cy), r, -pi * 0.5f, pi * 0.5f, seg);     // right cap: top -> right -> bottom
    }
    else
    {
        const float cx = x0 + r;
        dl->PathArcTo(ImVec2(cx, y0 + r), r, pi, pi * 2.f, seg);              // top cap: left -> top -> right
        dl->PathArcTo(ImVec2(cx, y1 - r), r, 0.f, pi, seg);                   // bottom cap: right -> bottom -> left
    }
}

void CapsuleFill(ImDrawList* const dl, const float x0, const float y0, const float x1, const float y1, const ImU32 col)
{
    CapsulePath(dl, x0, y0, x1, y1);
    dl->PathFillConvex(col);
}

void CapsuleStroke(ImDrawList* const dl, const float x0, const float y0, const float x1, const float y1, const ImU32 col, const float thickness)
{
    CapsulePath(dl, x0, y0, x1, y1);
    dl->PathStroke(col, true, thickness);
}

// Microphone glyph centered at (cx, cy), size S: capsule with grille, U holder, stem and base.
// Every stroke has round caps so the shape stays clean at any size; "slash" adds an outlined cross-out.
void DrawMicGlyphVector(ImDrawList* const dl, const float cx, const float cy, const float S, const ImU32 col, const bool slash)
{
    const float th = (std::max)(1.5f, 0.09f * S);
    const float R = 0.30f * S;
    const float top = cy - 0.10f * S;
    const float mid = cy + 0.02f * S;
    const float baseY = cy + 0.45f * S;
    const int alpha = static_cast<int>((col >> 24) & 0xff);

    // capsule
    CapsuleFill(dl, cx - 0.17f * S, cy - 0.47f * S, cx + 0.17f * S, cy + 0.09f * S, col);

    // grille lines (only when big enough to be readable)
    if (S >= 15.f)
    {
        const ImU32 grille = IM_COL32(0, 0, 0, static_cast<int>(alpha * 0.30f));

        for (const float gy : { -0.31f, -0.20f, -0.09f })
            dl->AddLine(ImVec2(cx - 0.08f * S, cy + gy * S), ImVec2(cx + 0.08f * S, cy + gy * S), grille, (std::max)(1.f, 0.045f * S));
    }

    // holder: left side -> bottom arc -> right side
    dl->PathLineTo(ImVec2(cx - R, top));
    dl->PathArcTo(ImVec2(cx, mid), R, 3.14159265f, 0.f, 20);
    dl->PathLineTo(ImVec2(cx + R, top));
    dl->PathStroke(col, false, th);

    // stem and base
    dl->AddLine(ImVec2(cx, mid + R), ImVec2(cx, baseY), col, th);
    dl->AddLine(ImVec2(cx - 0.16f * S, baseY), ImVec2(cx + 0.16f * S, baseY), col, th);

    // round caps
    dl->AddCircleFilled(ImVec2(cx - R, top), th * 0.5f, col, 12);
    dl->AddCircleFilled(ImVec2(cx + R, top), th * 0.5f, col, 12);
    dl->AddCircleFilled(ImVec2(cx - 0.16f * S, baseY), th * 0.5f, col, 12);
    dl->AddCircleFilled(ImVec2(cx + 0.16f * S, baseY), th * 0.5f, col, 12);

    if (slash)
    {
        const ImVec2 a(cx - 0.38f * S, cy - 0.38f * S), b(cx + 0.38f * S, cy + 0.40f * S);

        dl->AddLine(a, b, IM_COL32(0, 0, 0, static_cast<int>(alpha * 0.55f)), th * 2.2f);
        dl->AddLine(a, b, col, th);
        dl->AddCircleFilled(a, th * 0.5f, col, 12);
        dl->AddCircleFilled(b, th * 0.5f, col, 12);
    }
}

// The speaking-head icon (same as the voice box); falls back to the vector microphone if the texture is missing
void DrawMicGlyph(ImDrawList* const dl, const float cx, const float cy, const float S, const ImU32 col, const bool slash = false)
{
    if (!MicroIcon::DrawHeadIcon(dl, cx, cy, S * 1.05f, col, slash))
        DrawMicGlyphVector(dl, cx, cy, S, col, slash);
}

// Soft drop shadow under a rounded rectangle (three growing translucent layers)
void DrawShadow(ImDrawList* const dl, const float x0, const float y0, const float x1, const float y1, const float rounding, const float strength)
{
    const float grow[3] { 3.f, 2.f, 1.f };
    const float alpha[3] { 0.10f, 0.14f, 0.20f };

    for (int i = 0; i < 3; ++i)
        CapsuleFill(dl, x0 - grow[i], y0 - grow[i] + 1.f, x1 + grow[i], y1 + grow[i] + 1.f,
            IM_COL32(0, 0, 0, static_cast<int>(255.f * std::clamp(alpha[i] * strength, 0.f, 1.f))));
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

            if (const std::string playerName = SafeName(pPlayerPool->GetName(playerId)); !playerName.empty())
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

                    ImGui::TextColored(color, "%s (%hu)", playerName.c_str(), playerId);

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
        const std::string playerName = SafeName(pPlayerPool->GetName(playerId));
        if (playerName.empty()) continue;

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

            // short fade-in when a player starts talking
            if (const DWORD st = SpeakerList::startTicks[playerId]; st != 0 && now - st < 160)
            {
                const float f = static_cast<float>(now - st) / 160.f;
                row.alpha = f * f * (3.f - 2.f * f);
            }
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
        const std::string selfName = SafeName(pPlayerPool->GetLocalPlayerName());

        Row self { 0xffff, true, talking, talking ? 1.f : talkLevel, 0.f, selfName.empty() ? std::string("You") : selfName, {}, 0 };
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

    // snap text to whole pixels (fractional positions blur the font)
    const auto snap = [](const float v) { return static_cast<float>(static_cast<int>(v + 0.5f)); };

    // ---------------- status pill: [mic] TALKING [* Local] ----------------
    if (showPill)
    {
        const char* label = "READY";
        int lr = 200, lg = 205, lb = 210;
        int br = 130, bg = 135, bb = 140;

        if (talking)          { label = "TALKING"; lr = 120; lg = 235; lb = 140; br = 70;  bg = 210; bb = 100; }
        else if (serverMuted) { label = "MUTED";   lr = 255; lg = 100; lb = 100; br = 230; bg = 80;  bb = 80;  }
        else if (noMic)       { label = "NO MIC";  lr = 255; lg = 100; lb = 100; br = 230; bg = 80;  bb = 80;  }
        else if (micOff)      { label = "MIC OFF"; lr = 255; lg = 165; lb = 80;  br = 235; bg = 140; bb = 60;  }

        const float ph = fs * 2.5f;
        const float circle = ph - fs * 0.55f;
        const float labelW = textSize(label).x;
        const bool hasChannel = hud.pillChannel && channelName[0] != '\0';
        const float chW = hasChannel ? textSize(channelName).x : 0.f;
        const float innerH = ph - fs * 0.75f;
        const float innerW = hasChannel ? fs * 0.9f + fs * 0.8f + chW + fs * 0.7f : 0.f;

        const float pw = fs * 0.3f + circle + fs * 0.65f + labelW + (hasChannel ? fs * 0.7f + innerW + fs * 0.3f : fs * 0.5f);
        const float pulse = 0.5f + 0.5f * sinf(t * 7.f);
        const float ring = (std::max)(1.2f, fs * 0.11f);

        DrawShadow(dl, x, y, x + pw, y + ph, ph * 0.5f, op);
        CapsuleFill(dl, x, y, x + pw, y + ph, Rgba(11, 14, 18, 0.82f * op));
        CapsuleStroke(dl, x + ring * 0.5f, y + ring * 0.5f, x + pw - ring * 0.5f, y + ph - ring * 0.5f, Rgba(br, bg, bb, 0.9f * op), ring);

        const float cx = x + fs * 0.3f + circle * 0.5f;
        const float cy = y + ph * 0.5f;

        if (talking)
            dl->AddCircle(ImVec2(cx, cy), circle * 0.5f + fs * 0.12f * pulse, Rgba(br, bg, bb, 0.35f * (1.f - pulse) * op), 32, 1.2f);

        dl->AddCircleFilled(ImVec2(cx, cy), circle * 0.5f, Rgba(br, bg, bb, 0.20f * op), 32);
        dl->AddCircle(ImVec2(cx, cy), circle * 0.5f, Rgba(br, bg, bb, 0.55f * op), 32, 1.f);
        DrawMicGlyph(dl, cx, cy, circle * 0.74f, Rgba(lr, lg, lb, op), serverMuted || noMic || micOff);

        const float tx = x + fs * 0.3f + circle + fs * 0.65f;
        text(snap(tx), snap(cy - fs * 0.5f), Rgba(lr, lg, lb, op), label);

        if (hasChannel)
        {
            const float ix = tx + labelW + fs * 0.7f;
            const float iy = cy - innerH * 0.5f;

            CapsuleFill(dl, ix, iy, ix + innerW, iy + innerH, Rgba(92, 18, 24, 0.88f * op));
            CapsuleStroke(dl, ix + 0.5f, iy + 0.5f, ix + innerW - 0.5f, iy + innerH - 0.5f, Rgba(255, 70, 70, 0.40f * op), 1.f);
            dl->AddCircleFilled(ImVec2(ix + fs * 0.85f, cy), fs * 0.27f, Rgba(255, 70, 70, 0.30f * op), 20);
            dl->AddCircleFilled(ImVec2(ix + fs * 0.85f, cy), fs * 0.19f, Rgba(255, 50, 50, op), 20);
            text(snap(ix + fs * 1.4f), snap(cy - fs * 0.5f), Rgba(255, 255, 255, op), channelName);
        }

        y += ph + fs * 0.55f;
    }

    // ---------------- speaker rows ----------------
    const float rowH = fs * 1.85f;
    const float rowGap = fs * 0.2f;
    const float micSize = fs * 1.3f;

    for (const Row& row : rows)
    {
        const float a = row.alpha * op;
        const float cy = y + rowH * 0.5f;

        // content strings
        std::string nick = row.name;
        if (hud.showId && !row.self) nick += " (" + std::to_string(row.id) + ")";

        std::vector<std::string> tagText;
        for (const Tag& tag : row.tags) tagText.push_back("[" + tag.name + "]");

        char distBuf[24] { 0 };
        if (hud.showDistance && row.distance >= 0.f && !row.self)
            std::snprintf(distBuf, sizeof(distBuf), "%.0fm", row.distance);

        // row width first, so the capsule background hugs the content
        float w = fs * 0.55f + fs * 0.64f;
        if (hud.showMic) w += micSize + fs * 0.45f; else w += fs * 0.4f;
        w += textSize(nick.c_str()).x + fs * 0.6f;
        for (const std::string& tt : tagText) w += textSize(tt.c_str()).x + fs * 0.5f;
        if (distBuf[0] != '\0') w += textSize(distBuf).x + fs * 0.5f;
        if (row.active && hud.showMic) w += fs * 1.05f;
        w += fs * 0.2f;

        DrawShadow(dl, x, y, x + w, y + rowH, rowH * 0.5f, 0.6f * a);
        CapsuleFill(dl, x, y, x + w, y + rowH, Rgba(8, 10, 14, 0.46f * a));
        CapsuleStroke(dl, x + 0.5f, y + 0.5f, x + w - 0.5f, y + rowH - 0.5f, Rgba(255, 255, 255, 0.06f * a), 1.f);

        float cx = x + fs * 0.75f;

        // dot (stream color, red by default like the "Local" stream)
        const D3DCOLOR dotColor = (hud.streamColorDot && row.dot != 0) ? row.dot : 0x00ff3030;
        dl->AddCircleFilled(ImVec2(cx, cy), fs * 0.34f, FromD3d(dotColor, 0.28f * a), 20);
        dl->AddCircleFilled(ImVec2(cx, cy), fs * 0.23f, FromD3d(dotColor, a), 20);

        // mic icon: green + pulsing glow while speaking, grey while the row lingers
        if (hud.showMic)
        {
            cx += fs * 0.64f + micSize * 0.5f;

            if (row.active)
            {
                const float pulse = 0.5f + 0.5f * sinf(t * 8.f + static_cast<float>(row.id));
                dl->AddCircleFilled(ImVec2(cx, cy), micSize * (0.62f + 0.08f * pulse), Rgba(70, 220, 110, (0.10f + 0.10f * pulse) * a), 28);
                DrawMicGlyph(dl, cx, cy, micSize, Rgba(95, 238, 135, a));
            }
            else
            {
                DrawMicGlyph(dl, cx, cy, micSize, Rgba(150, 155, 160, a * 0.8f));
            }

            cx += micSize * 0.5f + fs * 0.45f;
        }
        else cx += fs * 0.64f + fs * 0.4f;

        // nickname
        text(snap(cx), snap(cy - fs * 0.5f), row.self ? Rgba(150, 230, 170, a) : Rgba(255, 255, 255, a), nick.c_str());
        cx += textSize(nick.c_str()).x + fs * 0.6f;

        // [Channel] tags
        for (const std::string& tt : tagText)
        {
            text(snap(cx), snap(cy - fs * 0.5f), Rgba(205, 210, 215, a), tt.c_str());
            cx += textSize(tt.c_str()).x + fs * 0.5f;
        }

        // distance
        if (distBuf[0] != '\0')
        {
            text(snap(cx), snap(cy - fs * 0.5f), Rgba(160, 165, 170, a * 0.9f), distBuf);
            cx += textSize(distBuf).x + fs * 0.5f;
        }

        // little equalizer while speaking
        if (row.active && hud.showMic)
        {
            const float bw = fs * 0.14f;
            const float bgap = fs * 0.10f;

            for (int i = 0; i < 3; ++i)
            {
                const float h = fs * (0.35f + 0.45f * (0.5f + 0.5f * sinf(t * 9.f + static_cast<float>(i) * 1.7f + static_cast<float>(row.id))));
                const float bx = cx + static_cast<float>(i) * (bw + bgap);

                CapsuleFill(dl, bx, cy - h * 0.5f, bx + bw, cy + h * 0.5f, Rgba(95, 238, 135, 0.95f * a));
            }
        }

        y += rowH + rowGap;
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
                const float r = vIconSize * 0.55f;

                // speech-bubble: dark disc, pulsing ring, little tail pointing at the player
                dl->AddTriangleFilled(ImVec2(cx - r * 0.28f, cy + r * 0.86f), ImVec2(cx + r * 0.28f, cy + r * 0.86f), ImVec2(cx, cy + r * 1.28f), Rgba(10, 12, 16, 0.80f * op));
                dl->AddCircleFilled(ImVec2(cx, cy), r, Rgba(10, 12, 16, 0.80f * op), 32);
                dl->AddCircle(ImVec2(cx, cy), r, Rgba(80, 230, 120, 0.85f * op), 32, (std::max)(1.f, vIconSize * 0.06f));
                dl->AddCircle(ImVec2(cx, cy), r + vIconSize * 0.10f * pulse, Rgba(80, 230, 120, 0.45f * (1.f - pulse) * op), 32, 1.f);
                DrawMicGlyph(dl, cx, cy, vIconSize * 0.80f, Rgba(95, 238, 135, op));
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

    if (SpeakerList::playerStreams[speaker].empty())
        SpeakerList::startTicks[speaker] = GetTickCount();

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
std::array<DWORD, MAX_PLAYERS> SpeakerList::startTicks;
