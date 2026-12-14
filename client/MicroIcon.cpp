/*
    This is a SampVoice project file
    Developer: CyberMor <cyber.mor.2020@gmail.ru>

    See more here https://github.com/CyberMor/sampvoice

    Copyright (c) Daniel (CyberMor) 2020 All rights reserved
*/

#include "MicroIcon.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <util/Logger.h>
#include <util/GameUtil.h>
#include <util/Render.h>
#include <util/ImGuiUtil.h>
#include <imgui/imgui.h>

#include "PluginConfig.h"
// mic state comes from Plugin.cpp (not included here: Plugin.h pulls WinSock2.h after windows.h)
extern "C" int SvGetMicState();
extern "C" float SvGetInputLevel();

namespace {

// hunger.lua (moonloader) publishes where its first slot is; sampvoice fills that slot with the voice box.
// Link = "x y size spacing vertical cellH" in moonloader\\config\\sv_voice_link.txt, refreshed twice a second by the script.
// The file is only trusted while it is fresh, so no script running = normal position.
// Other scripts (full screen map, menus, wheels...) hide the voice box by holding the global atom SAMPVOICE_HIDE while their UI is
// open (atoms are ref counted, so several scripts can hold it at once). GPSRADAR_BIGMAP_OPEN counts too.
bool OverlayWantsIconHidden()
{
    static bool hide { false };
    static DWORD lastCheck { 0 };

    const DWORD now = GetTickCount();

    if (lastCheck == 0 || now - lastCheck >= 100)
    {
        lastCheck = now;
        hide = GlobalFindAtomA("SAMPVOICE_HIDE") != 0 || GlobalFindAtomA("GPSRADAR_BIGMAP_OPEN") != 0;
    }

    return hide;
}

bool ReadHudLink(float& x, float& y, float& size)
{
    static float cx { 0.f }, cy { 0.f }, csize { 0.f };
    static bool cvalid { false };
    static DWORD lastCheck { 0 };
    static char path[MAX_PATH] { 0 };

    const DWORD now = GetTickCount();

    if (path[0] == '\0')
    {
        char exe[MAX_PATH] { 0 };
        if (GetModuleFileNameA(nullptr, exe, MAX_PATH) == 0) return false;

        char* slash = std::strrchr(exe, '\\');
        if (slash == nullptr) return false;
        *(slash + 1) = '\0';

        std::snprintf(path, sizeof(path), "%smoonloader\\config\\sv_voice_link.txt", exe);
    }

    if (lastCheck == 0 || now - lastCheck >= 250)
    {
        lastCheck = now;
        cvalid = false;

        WIN32_FILE_ATTRIBUTE_DATA info;
        if (GetFileAttributesExA(path, GetFileExInfoStandard, &info))
        {
            FILETIME sysTime;
            GetSystemTimeAsFileTime(&sysTime);

            ULARGE_INTEGER a, b;
            a.LowPart = sysTime.dwLowDateTime;            a.HighPart = sysTime.dwHighDateTime;
            b.LowPart = info.ftLastWriteTime.dwLowDateTime; b.HighPart = info.ftLastWriteTime.dwHighDateTime;

            // fresh = written in the last 3 seconds (100 ns units)
            if (a.QuadPart >= b.QuadPart && a.QuadPart - b.QuadPart < 30000000ull)
            {
                if (FILE* const file = std::fopen(path, "r"))
                {
                    float px, py, psize;
                    if (std::fscanf(file, "%f %f %f", &px, &py, &psize) == 3 && psize >= 10.f && psize <= 400.f)
                    {
                        cx = px; cy = py; csize = psize;
                        cvalid = true;
                    }
                    std::fclose(file);
                }
            }
        }
    }

    x = cx; y = cy; size = csize;
    return cvalid;
}

}

bool MicroIcon::Init(IDirect3DDevice9* const pDevice, const Resource& rPassiveIcon,
    const Resource& rActiveIcon, const Resource& rMutedIcon) noexcept
{
    if (pDevice == nullptr)
        return false;

    if (MicroIcon::initStatus)
        return false;

    try
    {
        MicroIcon::tPassiveIcon = MakeTexture(pDevice, rPassiveIcon);
        MicroIcon::tActiveIcon = MakeTexture(pDevice, rActiveIcon);
        MicroIcon::tMutedIcon = MakeTexture(pDevice, rMutedIcon);
    }
    catch (const std::exception& exception)
    {
        Logger::LogToFile("[sv:err:microicon:init] : failed to create icons");
        MicroIcon::tPassiveIcon.reset();
        MicroIcon::tActiveIcon.reset();
        MicroIcon::tMutedIcon.reset();
        return false;
    }

    MicroIcon::SetPassiveIcon();

    if (!PluginConfig::IsMicroLoaded())
    {
        PluginConfig::SetMicroLoaded(true);
        MicroIcon::ResetConfigs();
    }

    // tell hunger.lua that sampvoice is here (it keeps the first slot of its row free); set once per process
    static bool atomSet { false };
    if (!atomSet)
    {
        atomSet = true;
        GlobalAddAtomA("SAMPVOICE_HUD_LINK");
    }

    MicroIcon::initStatus = true;
    MicroIcon::SyncConfigs();

    Logger::LogToFile("[sv:dbg:microicon:init] : icons created");

    return true;
}

void MicroIcon::Free() noexcept
{
    if (!MicroIcon::initStatus)
        return;

    MicroIcon::tPassiveIcon.reset();
    MicroIcon::tActiveIcon.reset();
    MicroIcon::tMutedIcon.reset();

    MicroIcon::initStatus = false;
}

void MicroIcon::Show() noexcept
{
    MicroIcon::showStatus = true;
}

bool MicroIcon::IsShowed() noexcept
{
    return MicroIcon::showStatus;
}

void MicroIcon::Hide() noexcept
{
    MicroIcon::showStatus = false;
}

void MicroIcon::SetPassiveIcon() noexcept
{
    MicroIcon::alphaLevelActiveIcon = 0;
    MicroIcon::alphaLevelDeviationActiveIcon = 0;
    MicroIcon::alphaLevelMutedIcon = 0;
    MicroIcon::alphaLevelDeviationMutedIcon = 0;

    MicroIcon::alphaLevelPassiveIcon = 255;
    MicroIcon::alphaLevelDeviationPassiveIcon = 0;
}

void MicroIcon::SetActiveIcon() noexcept
{
    MicroIcon::alphaLevelPassiveIcon = 0;
    MicroIcon::alphaLevelDeviationPassiveIcon = 0;
    MicroIcon::alphaLevelMutedIcon = 0;
    MicroIcon::alphaLevelDeviationMutedIcon = 0;

    MicroIcon::alphaLevelActiveIcon = 255;
    MicroIcon::alphaLevelDeviationActiveIcon = 0;
}

void MicroIcon::SetMutedIcon() noexcept
{
    MicroIcon::alphaLevelPassiveIcon = 0;
    MicroIcon::alphaLevelDeviationPassiveIcon = 0;
    MicroIcon::alphaLevelActiveIcon = 0;
    MicroIcon::alphaLevelDeviationActiveIcon = 0;

    MicroIcon::alphaLevelMutedIcon = 255;
    MicroIcon::alphaLevelDeviationMutedIcon = 0;
}

void MicroIcon::SwitchToPassiveIcon() noexcept
{
    MicroIcon::alphaLevelDeviationActiveIcon = kAlphaLevelDecrementDeviation;
    MicroIcon::alphaLevelDeviationMutedIcon = kAlphaLevelDecrementDeviation;

    MicroIcon::alphaLevelDeviationPassiveIcon = kAlphaLevelIncrementDeviation;
}

void MicroIcon::SwitchToActiveIcon() noexcept
{
    MicroIcon::alphaLevelDeviationPassiveIcon = kAlphaLevelDecrementDeviation;
    MicroIcon::alphaLevelDeviationMutedIcon = kAlphaLevelDecrementDeviation;

    MicroIcon::alphaLevelDeviationActiveIcon = kAlphaLevelIncrementDeviation;
}

void MicroIcon::SwitchToMutedIcon() noexcept
{
    MicroIcon::alphaLevelDeviationPassiveIcon = kAlphaLevelDecrementDeviation;
    MicroIcon::alphaLevelDeviationActiveIcon = kAlphaLevelDecrementDeviation;

    MicroIcon::alphaLevelDeviationMutedIcon = kAlphaLevelIncrementDeviation;
}

void MicroIcon::Render() noexcept
{
    if (!MicroIcon::initStatus)
        return;

    if (!MicroIcon::showStatus)
        return;

    if (OverlayWantsIconHidden())
    {
        MicroIcon::pendingValid = false;
        return;
    }

    float vIconSize { 0.f };

    if (!Render::ConvertBaseYValueToScreenYValue(kBaseIconSize, vIconSize))
        return;

    vIconSize *= PluginConfig::GetMicroIconScale();

    float vIconX = PluginConfig::GetMicroIconPositionX();
    float vIconY = PluginConfig::GetMicroIconPositionY();

    float linkX { 0.f }, linkY { 0.f }, linkSize { 0.f };
    const bool linked = ReadHudLink(linkX, linkY, linkSize);

    if (!linked && (vIconX < 0.f || vIconY < 0.f))
    {
        CRect radarRect;

        if (!GameUtil::GetRadarRect(radarRect))
            return;

        float vIconPadding { 0.f };

        if (!Render::ConvertBaseYValueToScreenYValue(kBaseIconPadding, vIconPadding))
            return;

        vIconX = radarRect.left + (radarRect.right - radarRect.left) / 2.f;
        vIconY = radarRect.top - (vIconPadding + vIconSize / 2.f);
    }

    if (linked)
    {
        // sit exactly in the slot hunger.lua reserved: same box size, same top-left corner
        vIconSize = linkSize / 1.15f;                       // DrawShapes draws the box at 1.15 x icon size
        vIconX = linkX + (linkSize - vIconSize) * 0.5f;
        vIconY = linkY + (linkSize - vIconSize) * 0.5f;
    }
    else
    {
        vIconX -= vIconSize / 2.f;
        vIconY -= vIconSize / 2.f;
    }
    MicroIcon::pendingLinked = linked;
    MicroIcon::pendingLinkX = linkX;
    MicroIcon::pendingLinkY = linkY;
    MicroIcon::pendingLinkSize = linkSize;

    static bool firstRenderLogged { false };
    if (!firstRenderLogged)
    {
        firstRenderLogged = true;
        Logger::LogToFile("[sv:dbg:microicon:render] : first draw x=%.1f y=%.1f size=%.1f alpha(passive/active/muted)=%d/%d/%d",
            vIconX, vIconY, vIconSize, MicroIcon::alphaLevelPassiveIcon,
            MicroIcon::alphaLevelActiveIcon, MicroIcon::alphaLevelMutedIcon);
    }

    // vector microphone icon (same look as the server_info_widget.lua glyph), no PNG textures
    const int micState = SvGetMicState();
    const bool talking = (micState & 4) != 0;
    const bool muted = (micState & 2) != 0 || (micState & 1) == 0 || (micState & 8) == 0;

    static float talkLevel { 0.f };
    talkLevel += ((talking ? 1.f : 0.f) - talkLevel) * 0.25f;

    // fade when idle: dim after a few quiet seconds, wake up on speech / state change / open menu
    static int lastMicState { -1 };
    static DWORD lastActiveTick { GetTickCount() };
    static float fadeAlpha { 1.f };

    const DWORD nowTick = GetTickCount();
    if (talking || micState != lastMicState || MicroIcon::menuFrameShared)
        lastActiveTick = nowTick;
    lastMicState = micState;

    // icon look is fixed now (hunger.lua PNG style): no fade option
    (void)lastActiveTick;
    fadeAlpha = 1.f;

    MicroIcon::pendingAlpha = linked ? 1.f : fadeAlpha;   // inside the hunger row: never fade, it must look like the other tiles
    MicroIcon::pendingX = vIconX;
    MicroIcon::pendingY = vIconY;
    MicroIcon::pendingSize = vIconSize;
    MicroIcon::pendingMuted = muted;
    MicroIcon::pendingLevel = talkLevel;

    // real microphone level (0..1) with a slow fall, shown as the liquid fill + number
    static float inputLevel { 0.f };
    inputLevel = (std::max)((std::min)(1.f, std::pow(SvGetInputLevel(), 0.6f) * 1.3f), inputLevel - 0.025f);
    MicroIcon::pendingInput = talking ? inputLevel : inputLevel * 0.5f;

    // While the plugin menu is open it owns the ImGui frame: a second NewFrame in the same
    // tick would swallow mouse clicks, so the icon is drawn from inside the menu's frame instead
    if (MicroIcon::menuFrameShared)
    {
        MicroIcon::pendingValid = true;
        return;
    }

    if (!ImGuiUtil::BeginRender())
        return;

    MicroIcon::DrawShapes();

    ImGuiUtil::EndRender();
}

void MicroIcon::RenderOverlay() noexcept
{
    if (!MicroIcon::pendingValid)
        return;

    MicroIcon::pendingValid = false;
    MicroIcon::DrawShapes();
}

void MicroIcon::SetMenuFrameShared(const bool shared) noexcept
{
    MicroIcon::menuFrameShared = shared;
    if (!shared) MicroIcon::pendingValid = false;
}

namespace {

// rounded rectangle outline from smooth arcs (ImGui's own rounding is only ~3 segments per corner)
void RoundRectPath(ImDrawList* const dl, const float x0, const float y0, const float x1, const float y1, const float r)
{
    const float pi = 3.14159265f;
    const int seg = std::clamp(static_cast<int>(r * 0.6f) + 8, 8, 24);

    dl->PathArcTo(ImVec2(x0 + r, y0 + r), r, pi, pi * 1.5f, seg);
    dl->PathArcTo(ImVec2(x1 - r, y0 + r), r, pi * 1.5f, pi * 2.f, seg);
    dl->PathArcTo(ImVec2(x1 - r, y1 - r), r, 0.f, pi * 0.5f, seg);
    dl->PathArcTo(ImVec2(x0 + r, y1 - r), r, pi * 0.5f, pi, seg);
}

void RoundRectStroke(ImDrawList* const dl, const float x0, const float y0, const float x1, const float y1, const float r, const ImU32 col, const float th)
{
    RoundRectPath(dl, x0, y0, x1, y1, r);
    dl->PathStroke(col, true, th);
}

// vertical extent of a rounded box at column x -> [top, bottom]
void BoxExtent(const float x, const float x0, const float y0, const float x1, const float y1, const float r, float& top, float& bottom)
{
    float inset = 0.f;

    if (x < x0 + r)       { const float dx = x0 + r - x; inset = r - std::sqrt((std::max)(0.f, r * r - dx * dx)); }
    else if (x > x1 - r)  { const float dx = x - (x1 - r); inset = r - std::sqrt((std::max)(0.f, r * r - dx * dx)); }

    top = y0 + inset;
    bottom = y1 - inset;
}

ImU32 Mix(const ImU32 a, const ImU32 b, const float t)
{
    const auto ch = [&](const int sh) { return static_cast<int>(static_cast<float>((a >> sh) & 0xff) + (static_cast<float>((b >> sh) & 0xff) - static_cast<float>((a >> sh) & 0xff)) * t); };
    return IM_COL32(ch(IM_COL32_R_SHIFT), ch(IM_COL32_G_SHIFT), ch(IM_COL32_B_SHIFT), ch(IM_COL32_A_SHIFT));
}

}

bool MicroIcon::DrawHeadIcon(ImDrawList* const dl, const float cx, const float cy, const float size, const unsigned int color, const bool slash) noexcept
{
    if (!MicroIcon::initStatus || MicroIcon::tPassiveIcon == nullptr || MicroIcon::tPassiveIcon->GetTexture() == nullptr)
        return false;

    const float h = size * 0.5f;

    dl->AddImage((ImTextureID)MicroIcon::tPassiveIcon->GetTexture(), ImVec2(cx - h, cy - h), ImVec2(cx + h, cy + h),
        ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), color);

    if (slash)
    {
        const float th = (std::max)(1.5f, 0.09f * size);
        const ImVec2 a(cx - 0.40f * size, cy - 0.40f * size), b(cx + 0.40f * size, cy + 0.40f * size);

        dl->AddLine(a, b, IM_COL32(0, 0, 0, static_cast<int>(((color >> IM_COL32_A_SHIFT) & 0xff) * 0.6f)), th * 2.2f);
        dl->AddLine(a, b, color, th);
        dl->AddCircleFilled(a, th * 0.5f, color, 12);
        dl->AddCircleFilled(b, th * 0.5f, color, 12);
    }

    return true;
}

// HUD-style voice box (same look as the FiveM hud): rounded dark box, rising liquid = mic level,
// speaking-head icon, glowing border + pulse while talking, level number below
void MicroIcon::DrawShapes() noexcept
{
    if (MicroIcon::pendingLinked)
    {
        MicroIcon::DrawLinkedBox();
        return;
    }

    ImDrawList* const dl = ImGui::GetOverlayDrawList();

    const float talkLevel = MicroIcon::pendingLevel;
    const float alphaScale = MicroIcon::pendingAlpha;
    const bool muted = MicroIcon::pendingMuted && talkLevel < 0.01f;
    const float level = std::clamp(MicroIcon::pendingInput, 0.f, 1.f);

    const float t = static_cast<float>(GetTickCount() % 1000000) / 1000.f;
    const float pulse = 0.5f + 0.5f * std::sin(t * 5.7f);

    const float S = MicroIcon::pendingSize;
    const float cx = MicroIcon::pendingX + S / 2.f;
    const float cy = MicroIcon::pendingY + S / 2.f;

    // box (a bit bigger than the icon base size, scales up a little while talking)
    const float B = S * 1.15f * (1.f + 0.05f * talkLevel * pulse);
    const float x0 = cx - B / 2.f, y0 = cy - B / 2.f, x1 = cx + B / 2.f, y1 = cy + B / 2.f;
    const float r = 0.25f * B;
    const float th = (std::max)(1.5f, 0.05f * B);

    // fixed hunger.lua palette (the old icon style / color menu is gone)
    constexpr D3DCOLOR cIdle = 0x00ffffff;
    constexpr D3DCOLOR cTalk = 0x004cd964;
    constexpr D3DCOLOR cMuted = 0x00ff5a5a;

    const auto toU32 = [&](const D3DCOLOR c, const float a) { return IM_COL32((c >> 16) & 0xff, (c >> 8) & 0xff, c & 0xff, static_cast<int>(255.f * std::clamp(a, 0.f, 1.f))); };
    const auto A = [&](const float a) { return a * alphaScale; };

    const ImU32 talkCol = toU32(cTalk, 1.f);
    const ImU32 borderIdle = IM_COL32(74, 85, 104, 255);

    // soft shadow
    for (int i = 0; i < 3; ++i)
    {
        const float g = 3.f - static_cast<float>(i);
        const float a = (0.10f + 0.05f * static_cast<float>(i)) * alphaScale;
        RoundRectPath(dl, x0 - g, y0 - g + 2.f, x1 + g, y1 + g + 2.f, r + g);
        dl->PathFillConvex(IM_COL32(0, 0, 0, static_cast<int>(255.f * a)));
    }

    // body gradient + liquid, drawn as thin vertical strips clipped to the rounded shape
    const int strips = std::clamp(static_cast<int>(B), 24, 96);
    const float sw = B / static_cast<float>(strips);

    const ImU32 bodyTop = IM_COL32(45, 55, 72, static_cast<int>(255.f * A(0.96f)));
    const ImU32 bodyBot = IM_COL32(26, 32, 44, static_cast<int>(255.f * A(0.96f)));

    const float fillH = B * level;
    const float fillTop = y1 - fillH;
    const float amp = fillH > 1.f ? (std::min)(0.05f * B, fillH * 0.5f) : 0.f;

    const ImU32 liqIdleTop = IM_COL32(88, 102, 126, static_cast<int>(255.f * A(0.95f)));
    const ImU32 liqIdleBot = IM_COL32(52, 62, 80, static_cast<int>(255.f * A(0.95f)));
    const ImU32 liqTalkTop = Mix(talkCol, IM_COL32(255, 255, 255, 255), 0.15f);
    const ImU32 liqTalkBot = Mix(talkCol, IM_COL32(0, 0, 0, 255), 0.45f);

    ImU32 liqTop = Mix(liqIdleTop, liqTalkTop, talkLevel);
    ImU32 liqBot = Mix(liqIdleBot, liqTalkBot, talkLevel);
    liqTop = (liqTop & 0x00ffffff) | (static_cast<ImU32>(255.f * A(0.92f)) << IM_COL32_A_SHIFT);
    liqBot = (liqBot & 0x00ffffff) | (static_cast<ImU32>(255.f * A(0.92f)) << IM_COL32_A_SHIFT);

    for (int i = 0; i < strips; ++i)
    {
        const float sx0 = x0 + sw * static_cast<float>(i);
        const float sx1 = sx0 + sw + 0.35f;      // tiny overlap, no seams
        const float mx = sx0 + sw * 0.5f;

        float top, bottom;
        BoxExtent(mx, x0, y0, x1, y1, r, top, bottom);

        dl->AddRectFilledMultiColor(ImVec2(sx0, top), ImVec2(sx1, bottom), bodyTop, bodyTop, bodyBot, bodyBot);

        if (fillH > 1.f)
        {
            const float wave = amp * (0.6f * std::sin(mx * 0.45f + t * 3.2f) + 0.4f * std::sin(mx * 0.9f - t * 2.1f));
            const float wy = (std::max)(top, fillTop + wave);

            if (wy < bottom)
                dl->AddRectFilledMultiColor(ImVec2(sx0, wy), ImVec2(sx1, bottom), liqTop, liqTop, liqBot, liqBot);
        }
    }

    // glow while talking
    if (talkLevel > 0.03f)
    {
        for (int i = 1; i <= 3; ++i)
        {
            const float g = static_cast<float>(i) * 0.09f * B * (0.7f + 0.3f * pulse);
            RoundRectStroke(dl, x0 - g, y0 - g, x1 + g, y1 + g, r + g, (talkCol & 0x00ffffff) |
                (static_cast<ImU32>(255.f * A(0.28f - 0.07f * static_cast<float>(i)) * talkLevel) << IM_COL32_A_SHIFT), th);
        }
    }

    // border: slate -> talk color, muted color when muted
    {
        ImU32 border = Mix(borderIdle, talkCol, talkLevel);
        if (muted) border = toU32(cMuted, 1.f);
        border = (border & 0x00ffffff) | (static_cast<ImU32>(255.f * A(0.95f)) << IM_COL32_A_SHIFT);

        RoundRectStroke(dl, x0 + th * 0.5f, y0 + th * 0.5f, x1 - th * 0.5f, y1 - th * 0.5f, r - th * 0.5f, border, th);
    }

    // speaking-head icon
    {
        ImU32 icon = toU32(cIdle, 1.f);   // stays light while talking (readable on the green liquid)
        if (muted) icon = toU32(cMuted, 1.f);
        icon = (icon & 0x00ffffff) | (static_cast<ImU32>(255.f * A(0.97f)) << IM_COL32_A_SHIFT);

        MicroIcon::DrawHeadIcon(dl, cx, cy, B * (MicroIcon::pendingLinked ? 0.52f : 0.62f), icon, muted);
    }

    // equalizer bars left of the box while transmitting (menu option)
    if (!MicroIcon::pendingLinked && false && talkLevel > 0.03f)
    {
        const float s = S / kBaseIconSize;
        const float bx0 = x0 - 30.f * s;
        const ImU32 barCol = IM_COL32((cTalk >> 16) & 0xff, (cTalk >> 8) & 0xff, cTalk & 0xff, static_cast<int>(230.f * talkLevel * alphaScale));

        for (int i = 0; i < 4; ++i)
        {
            const float bh = (4.f + (0.5f + 0.5f * std::sin(t * 9.f + static_cast<float>(i) * 1.7f)) * 13.f) * s * talkLevel;
            const float bx = bx0 + static_cast<float>(i) * 5.5f * s;
            dl->AddRectFilled(ImVec2(bx, cy - bh / 2.f), ImVec2(bx + 3.f * s, cy + bh / 2.f), barCol, 1.5f * s);
        }
    }
}

// Same tile as hunger.lua's DrawBox: diagonal gradient tile, liquid with two waves (always visible), full-color border,
// icon with a soft shadow. No glow / shadow / pulse / fade, so it sits in the row like the other tiles.
void MicroIcon::DrawLinkedBox() noexcept
{
    ImDrawList* const dl = ImGui::GetOverlayDrawList();

    const float x = MicroIcon::pendingLinkX, y = MicroIcon::pendingLinkY, size = MicroIcon::pendingLinkSize;
    const float talk = MicroIcon::pendingLevel;
    const bool muted = MicroIcon::pendingMuted && talk < 0.01f;
    const float pct = std::clamp(MicroIcon::pendingInput, 0.f, 1.f);
    const float now = static_cast<float>(GetTickCount() % 1000000) / 1000.f;

    struct Pal { float top[3], bot[3], bgA[3], bgB[3]; };
    const auto hex = [](const unsigned h, float* o) { o[0] = ((h >> 16) & 0xff) / 255.f; o[1] = ((h >> 8) & 0xff) / 255.f; o[2] = (h & 0xff) / 255.f; };
    const auto mkPal = [&](const unsigned a, const unsigned b, const unsigned c, const unsigned d) { Pal p; hex(a, p.top); hex(b, p.bot); hex(c, p.bgA); hex(d, p.bgB); return p; };

    const Pal idle = mkPal(0x4A5568, 0x2D3748, 0x2D3748, 0x1A202C);     // slate (old voice colors)
    const Pal speak = mkPal(0x4CD964, 0x34A853, 0x1E5631, 0x11331C);    // green (like the stamina tile)
    const Pal mute = mkPal(0xFF5A5A, 0xCC3B3B, 0x6B1A22, 0x451015);     // red

    Pal p;
    const Pal& from = muted ? mute : idle;
    const Pal& to = muted ? mute : speak;
    const float k = muted ? 0.f : talk;
    for (int i = 0; i < 3; ++i)
    {
        p.top[i] = from.top[i] + (to.top[i] - from.top[i]) * k;
        p.bot[i] = from.bot[i] + (to.bot[i] - from.bot[i]) * k;
        p.bgA[i] = from.bgA[i] + (to.bgA[i] - from.bgA[i]) * k;
        p.bgB[i] = from.bgB[i] + (to.bgB[i] - from.bgB[i]) * k;
    }

    const auto C = [](const float* c, const float a = 1.f) { return IM_COL32(static_cast<int>(c[0] * 255.f + 0.5f), static_cast<int>(c[1] * 255.f + 0.5f), static_cast<int>(c[2] * 255.f + 0.5f), static_cast<int>(a * 255.f + 0.5f)); };
    const auto L3 = [](const float* a, const float* b, const float t, float* o) { for (int i = 0; i < 3; ++i) o[i] = a[i] + (b[i] - a[i]) * t; };

    const float b = (std::max)(1.5f, size * 0.05f);
    const float r = size * 0.25f;
    const float ix = x + b, iy = y + b, is = size - 2.f * b, ir = r - b;
    const float bottom = iy + is;
    const float top = bottom - is * pct;

    // wave keyframes (liquidWave of the reference HUD), identical to WaveAt in hunger.lua
    const auto waveAt = [](float phase, float& dx, float& dy, float& sy)
    {
        static const float keys[5][3] = { { 0.f, 0.f, 1.f }, { 0.05f, -0.025f, 1.2f }, { -0.025f, -0.05f, 1.1f }, { -0.05f, -0.025f, 1.15f }, { 0.f, 0.f, 1.f } };
        phase -= std::floor(phase);
        const float pp = phase * 4.f;
        const int i = static_cast<int>(pp);
        float f = pp - static_cast<float>(i);
        f = f * f * (3.f - 2.f * f);
        dx = keys[i][0] + (keys[i + 1][0] - keys[i][0]) * f;
        dy = keys[i][1] + (keys[i + 1][1] - keys[i][1]) * f;
        sy = keys[i][2] + (keys[i + 1][2] - keys[i][2]) * f;
    };

    float dx1, dy1, sy1, dx2, dy2, sy2;
    waveAt(now / 4.f, dx1, dy1, sy1);
    waveAt(1.f - std::fmod(now / 3.f, 1.f), dx2, dy2, sy2);

    const float e1x = ix + is * 0.5f + dx1 * size, e1y = top + dy1 * size, e1ry = size * 0.20f * sy1;
    const float e2x = ix + is * 0.5f + dx2 * size, e2y = top + size * 0.05f + dy2 * size, e2ry = size * 0.15f * sy2;
    const float erx = is * 0.5f;

    float mid[3];
    L3(p.top, p.bot, 0.5f, mid);

    const int strips = std::clamp(static_cast<int>(size * 1.5f), 32, 160);
    const float sw = size / static_cast<float>(strips);

    const auto diag = [&](const float px, const float py, float* o)
    {
        const float t = std::clamp(((px - x) + (py - y)) / (2.f * size), 0.f, 1.f);
        L3(p.bgA, p.bgB, t, o);
    };

    for (int i = 0; i < strips; ++i)
    {
        const float sx0 = x + sw * static_cast<float>(i);
        const float sx1 = sx0 + sw + 0.3f;
        const float mx = sx0 + sw * 0.5f;

        // empty tile (diagonal gradient)
        float oTop, oBot;
        BoxExtent(mx, x, y, x + size, y + size, r, oTop, oBot);

        float c00[3], c10[3], c11[3], c01[3];
        diag(sx0, oTop, c00); diag(sx1, oTop, c10); diag(sx1, oBot, c11); diag(sx0, oBot, c01);
        dl->AddRectFilledMultiColor(ImVec2(sx0, oTop), ImVec2(sx1, oBot), C(c00), C(c10), C(c11), C(c01));

        if (mx < ix || mx > ix + is) continue;

        // inside of the border
        float inTop, inBot;
        BoxExtent(mx, ix, iy, ix + is, iy + is, ir, inTop, inBot);

        const auto gradRect = [&](const float y0, const float y1, const float g0, const float g1)
        {
            const float a = (std::max)(y0, inTop), z = (std::min)(y1, inBot);
            if (z <= a) return;

            const float ta = std::clamp((a - g0) / (g1 - g0), 0.f, 1.f), tz = std::clamp((z - g0) / (g1 - g0), 0.f, 1.f);
            float ca[3], cz[3];
            L3(p.top, p.bot, ta, ca); L3(p.top, p.bot, tz, cz);
            dl->AddRectFilledMultiColor(ImVec2(sx0, a), ImVec2(sx1, z), C(ca), C(ca), C(cz), C(cz));
        };

        // liquid level
        if (pct > 0.001f)
            gradRect(top, bottom, top, bottom);

        // wave 1 (same colors as the liquid)
        {
            const float u = (mx - e1x) / erx;
            if (std::fabs(u) < 1.f)
            {
                const float h = e1ry * std::sqrt(1.f - u * u);
                gradRect(e1y - h, e1y + h, e1y - e1ry, e1y + e1ry);
            }
        }

        // wave 2 (mid color, 70 %)
        {
            const float u = (mx - e2x) / erx;
            if (std::fabs(u) < 1.f)
            {
                const float h = e2ry * std::sqrt(1.f - u * u);
                const float a = (std::max)(e2y - h, inTop), z = (std::min)(e2y + h, inBot);
                if (z > a)
                    dl->AddRectFilled(ImVec2(sx0, a), ImVec2(sx1, z), C(mid, 0.7f));
            }
        }
    }

    // border (centered stroke inset by half its width)
    RoundRectStroke(dl, x + b * 0.5f, y + b * 0.5f, x + size - b * 0.5f, y + size - b * 0.5f, r - b * 0.5f, C(p.top), b);

    // icon: soft shadow, then white
    const float isz = size * 0.44f;
    const float cx = x + size * 0.5f, cy = y + size * 0.5f;
    const float so = (std::max)(1.f, size / 50.f);

    MicroIcon::DrawHeadIcon(dl, cx, cy + so, isz, IM_COL32(0, 0, 0, 77), false);
    MicroIcon::DrawHeadIcon(dl, cx, cy, isz, IM_COL32(255, 255, 255, 255), muted);
}

void MicroIcon::Update() noexcept
{
    if (MicroIcon::alphaLevelDeviationPassiveIcon != 0)
    {
        MicroIcon::alphaLevelPassiveIcon += MicroIcon::alphaLevelDeviationPassiveIcon;

        if (MicroIcon::alphaLevelPassiveIcon < 0)
        {
            MicroIcon::alphaLevelDeviationPassiveIcon = 0;
            MicroIcon::alphaLevelPassiveIcon = 0;
        }
        else if (MicroIcon::alphaLevelPassiveIcon > 255)
        {
            MicroIcon::alphaLevelDeviationPassiveIcon = 0;
            MicroIcon::alphaLevelPassiveIcon = 255;
        }
    }

    if (MicroIcon::alphaLevelDeviationActiveIcon != 0)
    {
        MicroIcon::alphaLevelActiveIcon += MicroIcon::alphaLevelDeviationActiveIcon;

        if (MicroIcon::alphaLevelActiveIcon < 0)
        {
            MicroIcon::alphaLevelDeviationActiveIcon = 0;
            MicroIcon::alphaLevelActiveIcon = 0;
        }
        else if (MicroIcon::alphaLevelActiveIcon > 255)
        {
            MicroIcon::alphaLevelDeviationActiveIcon = 0;
            MicroIcon::alphaLevelActiveIcon = 255;
        }
    }

    if (MicroIcon::alphaLevelDeviationMutedIcon != 0)
    {
        MicroIcon::alphaLevelMutedIcon += MicroIcon::alphaLevelDeviationMutedIcon;

        if (MicroIcon::alphaLevelMutedIcon < 0)
        {
            MicroIcon::alphaLevelDeviationMutedIcon = 0;
            MicroIcon::alphaLevelMutedIcon = 0;
        }
        else if (MicroIcon::alphaLevelMutedIcon > 255)
        {
            MicroIcon::alphaLevelDeviationMutedIcon = 0;
            MicroIcon::alphaLevelMutedIcon = 255;
        }
    }
}

int MicroIcon::GetMicroIconPositionX() noexcept
{
    return PluginConfig::GetMicroIconPositionX();
}

int MicroIcon::GetMicroIconPositionY() noexcept
{
    return PluginConfig::GetMicroIconPositionY();
}

D3DCOLOR MicroIcon::GetMicroIconColor() noexcept
{
    return PluginConfig::GetMicroIconColor();
}

float MicroIcon::GetMicroIconAngle() noexcept
{
    return PluginConfig::GetMicroIconAngle();
}

float MicroIcon::GetMicroIconScale() noexcept
{
    return PluginConfig::GetMicroIconScale();
}

void MicroIcon::SetMicroIconPositionX(const int x) noexcept
{
    PluginConfig::SetMicroIconPositionX(x);
}

void MicroIcon::SetMicroIconPositionY(const int y) noexcept
{
    PluginConfig::SetMicroIconPositionY(y);
}

void MicroIcon::SetMicroIconPosition(const int x, const int y) noexcept
{
    PluginConfig::SetMicroIconPositionX(x);
    PluginConfig::SetMicroIconPositionY(y);
}

void MicroIcon::SetMicroIconColor(const D3DCOLOR color) noexcept
{
    PluginConfig::SetMicroIconColor(color);
}

void MicroIcon::SetMicroIconAngle(const float angle) noexcept
{
    PluginConfig::SetMicroIconAngle(angle);
}

void MicroIcon::SetMicroIconScale(const float scale) noexcept
{
    PluginConfig::SetMicroIconScale(std::clamp(scale, 0.2f, 2.f));
}

void MicroIcon::ResetConfigs() noexcept
{
    PluginConfig::SetMicroIconScale(PluginConfig::kDefValMicroIconScale);
    PluginConfig::SetMicroIconPositionX(PluginConfig::kDefValMicroIconPositionX);
    PluginConfig::SetMicroIconPositionY(PluginConfig::kDefValMicroIconPositionY);
    PluginConfig::SetMicroIconColor(PluginConfig::kDefValMicroIconColor);
    PluginConfig::SetMicroIconAngle(PluginConfig::kDefValMicroIconAngle);
    PluginConfig::SetIconStyle(PluginConfig::kDefValIconStyle);
    PluginConfig::SetIconBars(PluginConfig::kDefValIconBars);
    PluginConfig::SetIconFade(PluginConfig::kDefValIconFade);
    PluginConfig::SetIconFadeDelay(PluginConfig::kDefValIconFadeDelay);
    PluginConfig::SetIconColorIdle(PluginConfig::kDefValIconColorIdle);
    PluginConfig::SetIconColorTalk(PluginConfig::kDefValIconColorTalk);
    PluginConfig::SetIconColorMuted(PluginConfig::kDefValIconColorMuted);
}

void MicroIcon::SyncConfigs() noexcept
{
    MicroIcon::SetMicroIconScale(PluginConfig::GetMicroIconScale());
    MicroIcon::SetMicroIconPositionX(PluginConfig::GetMicroIconPositionX());
    MicroIcon::SetMicroIconPositionY(PluginConfig::GetMicroIconPositionY());
    MicroIcon::SetMicroIconColor(PluginConfig::GetMicroIconColor());
    MicroIcon::SetMicroIconAngle(PluginConfig::GetMicroIconAngle());
}

bool MicroIcon::initStatus { false };
bool MicroIcon::showStatus { false };

int MicroIcon::alphaLevelPassiveIcon { 0 };
int MicroIcon::alphaLevelDeviationPassiveIcon { 0 };
TexturePtr MicroIcon::tPassiveIcon { nullptr };

int MicroIcon::alphaLevelActiveIcon { 0 };
int MicroIcon::alphaLevelDeviationActiveIcon { 0 };
TexturePtr MicroIcon::tActiveIcon { nullptr };

int MicroIcon::alphaLevelMutedIcon { 0 };
int MicroIcon::alphaLevelDeviationMutedIcon { 0 };
TexturePtr MicroIcon::tMutedIcon { nullptr };

bool MicroIcon::menuFrameShared { false };
bool MicroIcon::pendingValid { false };
float MicroIcon::pendingX { 0.f };
float MicroIcon::pendingY { 0.f };
float MicroIcon::pendingSize { 0.f };
bool MicroIcon::pendingMuted { false };
float MicroIcon::pendingLevel { 0.f };
float MicroIcon::pendingAlpha { 1.f };
float MicroIcon::pendingInput { 0.f };
bool MicroIcon::pendingLinked { false };
float MicroIcon::pendingLinkX { 0.f };
float MicroIcon::pendingLinkY { 0.f };
float MicroIcon::pendingLinkSize { 0.f };
