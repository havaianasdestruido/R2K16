/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */
#include "stdafx.h"
#include "Util/SoundEffect.h"
#include "Util/SoundChannel.h"
#include "Util/SoundService.h"
// No backend headers here (Phase 16): effects are created through
// SoundBackend::System.

namespace RBX { namespace Soundscape {

const char* const sSoundEffect = "SoundEffect";
const char* const sDistortionSoundEffect = "DistortionSoundEffect";

REFLECTION_BEGIN();
static Reflection::PropDescriptor<SoundEffect, bool> prop_enabled("Enabled", category_Behavior, &SoundEffect::getEnabled, &SoundEffect::setEnabled);
static Reflection::PropDescriptor<SoundEffect, int> prop_priority("Priority", category_Data, &SoundEffect::getPriority, &SoundEffect::setPriority);
static Reflection::PropDescriptor<DistortionSoundEffect, float> prop_level("Level", category_Data, &DistortionSoundEffect::getLevel, &DistortionSoundEffect::setLevel);
REFLECTION_END();

SoundEffect::SoundEffect() : enabled(true), priority(0), effect(NULL) {}
SoundEffect::~SoundEffect() { RBXASSERT(!effect); }

void SoundEffect::setEnabled(bool value)
{
    if (enabled == value) return;
    enabled = value;
    if (effect)
        SoundService::checkBackendResultNoThrow(effect->setBypass(!enabled), "setBypass", this, effect, effect->lastError());
    raiseChanged(prop_enabled);
}

void SoundEffect::setPriority(int value)
{
    if (priority == value) return;
    priority = value;
    if (SoundChannel* sound = Instance::fastDynamicCast<SoundChannel>(getParent()))
        sound->rebuildEffects();
    raiseChanged(prop_priority);
}

void SoundEffect::attach(SoundBackend::System* system, SoundBackend::Channel* channel)
{
    RBXASSERT(!effect);
    if (!system || !channel) return;
    effect = createEffect(system);
    if (!effect)
    {
        // Fail loudly: a DistortionSoundEffect that silently plays
        // dry (e.g. OpenAL before EFX parity) is exactly the fake
        // success Phase 16 forbids. The sound still plays.
        SoundService::checkBackendResultNoThrow(false, "create sound effect", this, system, system->lastError());
        return;
    }
    bool ok = effect->setBypass(!enabled);
    if (ok)
        ok = channel->addEffect(effect);
    if (!ok)
    {
        SoundService::checkBackendResultNoThrow(false, "attach sound effect", this, effect, channel->lastError().empty() ? effect->lastError() : channel->lastError());
        effect->release();
        delete effect;
        effect = NULL;
    }
}

void SoundEffect::detach(SoundBackend::Channel* channel)
{
    if (!effect) return;
    if (channel)
        SoundService::checkBackendResultNoThrow(channel->removeEffect(effect), "remove sound effect", this, effect, channel->lastError());
    SoundService::checkBackendResultNoThrow(effect->release(), "release sound effect", this, effect, effect->lastError());
    delete effect;
    effect = NULL;
}

DistortionSoundEffect::DistortionSoundEffect() : level(0.75f)
{
    setName(sDistortionSoundEffect);
}

void DistortionSoundEffect::setLevel(float value)
{
    // Reject NaN as well as clamping values to the supported range.
    if (value != value) return;
    value = G3D::clamp(value, 0.0f, 1.0f);
    if (level == value) return;
    level = value;
    if (getEffect())
        SoundService::checkBackendResultNoThrow(getEffect()->setDistortionLevel(level), "set distortion level", this, getEffect(), getEffect()->lastError());
    raiseChanged(prop_level);
}

SoundBackend::Effect* DistortionSoundEffect::createEffect(SoundBackend::System* system)
{
    SoundBackend::Effect* result = NULL;
    if (!system->createDistortionEffect(level, &result))
        return NULL; // reason in system->lastError(), logged by attach()
    return result;
}

} }
