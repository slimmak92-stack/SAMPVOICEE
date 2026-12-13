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

    const bool faded = PluginConfig::GetIconFade() &&
        (nowTick - lastActiveTick) > static_cast<DWORD>(PluginConfig::GetIconFadeDelay()) * 1000u;
    fadeAlpha += ((faded ? 0.15f : 1.f) - fadeAlpha) * 0.12f;

    MicroIcon::pendingAlpha = fadeAlpha;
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

    const D3DCOLOR cIdle = PluginConfig::GetIconColorIdle();
    const D3DCOLOR cTalk = PluginConfig::GetIconColorTalk();
    const D3DCOLOR cMuted = PluginConfig::GetIconColorMuted();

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
    if (!MicroIcon::pendingLinked && PluginConfig::GetIconBars() && talkLevel > 0.03f)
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
