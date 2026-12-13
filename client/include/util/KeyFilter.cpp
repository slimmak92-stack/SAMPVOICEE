/*
    This is a SampVoice project file
    Developer: CyberMor <cyber.mor.2020@gmail.ru>

    See more here https://github.com/CyberMor/sampvoice

    Copyright (c) Daniel (CyberMor) 2020 All rights reserved
*/

#include "KeyFilter.h"

#include "Logger.h"

bool KeyFilter::AddKey(const BYTE keyId) noexcept
{
    if (KeyFilter::statusKeys[keyId])
        return false;

    Logger::LogToFile("[dbg:keyfilter] : adding key (id:0x%hhx)...", keyId);

    KeyFilter::statusKeys[keyId] = true;

    return true;
}

bool KeyFilter::RemoveKey(const BYTE keyId) noexcept
{
    KeyFilter::PushReleaseEvent(keyId);

    if (!KeyFilter::statusKeys[keyId])
        return false;

    Logger::LogToFile("[dbg:keyfilter] : removing key (id:0x%hhx)...", keyId);

    KeyFilter::statusKeys[keyId] = false;

    return true;
}

void KeyFilter::RemoveAllKeys() noexcept
{
    Logger::LogToFile("[dbg:keyfilter] : removing all keys...");

    for (WORD keyId { 0 }; keyId < KeyFilter::statusKeys.size(); ++keyId)
        KeyFilter::RemoveKey(keyId);

    KeyFilter::activeKeys = 0;
}

void KeyFilter::ReleaseAllKeys() noexcept
{
    Logger::LogToFile("[dbg:keyfilter] : releasing all keys...");

    for (WORD keyId { 0 }; keyId < KeyFilter::statusKeys.size(); ++keyId)
        KeyFilter::PushReleaseEvent(keyId);

    KeyFilter::activeKeys = 0;
}

bool KeyFilter::PushPressEvent(const BYTE keyId) noexcept
{
    if (!KeyFilter::statusKeys[keyId])
        return false;

    if (KeyFilter::pressedKeys[keyId])
        return false;

    KeyFilter::pressedKeys[keyId] = KeyFilter::keyQueue
        .try_emplace(keyId, true, KeyFilter::activeKeys + 1);

    if (KeyFilter::pressedKeys[keyId])
        ++KeyFilter::activeKeys;

    return KeyFilter::pressedKeys[keyId];
}

bool KeyFilter::PushReleaseEvent(const BYTE keyId) noexcept
{
    if (!KeyFilter::pressedKeys[keyId])
        return false;

    KeyFilter::pressedKeys[keyId] = !KeyFilter::keyQueue
        .try_emplace(keyId, false, KeyFilter::activeKeys - 1);

    if (!KeyFilter::pressedKeys[keyId])
        --KeyFilter::activeKeys;

    return !KeyFilter::pressedKeys[keyId];
}

bool KeyFilter::PopEvent(KeyEvent& event) noexcept
{
    if (KeyFilter::keyQueue.empty())
        return false;

    event = *KeyFilter::keyQueue.front();
    KeyFilter::keyQueue.pop();

    return true;
}

void KeyFilter::SetToggleMode(const bool enabled) noexcept
{
    if (KeyFilter::toggleMode.exchange(enabled) == enabled)
        return;

    Logger::LogToFile("[dbg:keyfilter] : toggle mode %s", enabled ? "on" : "off");

    // mode changed: let go of everything so no key stays "stuck" talking
    KeyFilter::physicalDown.fill(false);
    KeyFilter::ReleaseAllKeys();
}

bool KeyFilter::IsToggleMode() noexcept
{
    return KeyFilter::toggleMode.load();
}

bool KeyFilter::PushKeyDown(const BYTE keyId) noexcept
{
    if (!KeyFilter::toggleMode.load())
        return KeyFilter::PushPressEvent(keyId);

    if (!KeyFilter::statusKeys[keyId])
        return false;

    // key repeat while the key is held: ignore, one physical press = one toggle
    if (KeyFilter::physicalDown[keyId])
        return false;

    KeyFilter::physicalDown[keyId] = true;

    return KeyFilter::pressedKeys[keyId]
        ? KeyFilter::PushReleaseEvent(keyId)
        : KeyFilter::PushPressEvent(keyId);
}

bool KeyFilter::PushKeyUp(const BYTE keyId) noexcept
{
    if (!KeyFilter::toggleMode.load())
        return KeyFilter::PushReleaseEvent(keyId);

    KeyFilter::physicalDown[keyId] = false;

    return false;
}

SPSCQueue<KeyEvent> KeyFilter::keyQueue { 256 };

std::array<bool, 256> KeyFilter::pressedKeys {};
std::array<bool, 256> KeyFilter::statusKeys {};

int KeyFilter::activeKeys { 0 };

std::atomic<bool> KeyFilter::toggleMode { false };
std::array<bool, 256> KeyFilter::physicalDown {};
