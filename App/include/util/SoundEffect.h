/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */
#pragma once

#include "v8tree/Instance.h"
#include "util/SoundBackend.h"

namespace RBX { namespace Soundscape {

extern const char* const sSoundEffect;
extern const char* const sDistortionSoundEffect;

// Effects are active only when they are direct children of a playing Sound.
class SoundEffect : public DescribedNonCreatable<SoundEffect, Instance, sSoundEffect>
{
    typedef DescribedNonCreatable<SoundEffect, Instance, sSoundEffect> Super;
    bool enabled;
    int priority;
    SoundBackend::Effect* effect;

protected:
    // Creates the backend effect, or returns NULL (with the reason
    // in system->lastError()) when the backend cannot provide it --
    // e.g. distortion on OpenAL until EFX parity lands. attach()
    // logs that failure instead of silently playing dry.
    virtual SoundBackend::Effect* createEffect(SoundBackend::System* system) = 0;
    SoundBackend::Effect* getEffect() const { return effect; }

public:
    SoundEffect();
    virtual ~SoundEffect();
    bool getEnabled() const { return enabled; }
    void setEnabled(bool value);
    int getPriority() const { return priority; }
    void setPriority(int value);

    void attach(SoundBackend::System* system, SoundBackend::Channel* channel);
    void detach(SoundBackend::Channel* channel);
};

class DistortionSoundEffect : public DescribedCreatable<DistortionSoundEffect, SoundEffect, sDistortionSoundEffect>
{
    float level;
protected:
    virtual SoundBackend::Effect* createEffect(SoundBackend::System* system);
public:
    DistortionSoundEffect();
    float getLevel() const { return level; }
    void setLevel(float value);
};

} }
