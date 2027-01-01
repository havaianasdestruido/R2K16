/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */
#pragma once

// Linux audio file decoding for the OpenAL Soft backend (Phase 15/16).
//
// Why this exists: OpenAL plays PCM buffers and decodes nothing.
// This is the decoder that fills that gap, per
// docs/linux-audio-decode.md:
// system libsndfile (>= 1.1.0; MP3 support only exists from 1.1.0 and
// 97 of the 99 shipped sounds in content/sounds/ are MP3, the other
// two in content/music/ are WAV). User audio reaches the same code by
// ContentId with no extension whitelist (App/util/Sound.cpp), so
// decoding sniffs the container from the bytes, exactly as FMOD did,
// and Ogg Vorbis/FLAC/Opus user content decodes too where the linked
// libsndfile was built with those formats.
//
// Two entry points because Sound::tryLoad has two shapes: a filename
// for files at/above MinSoundStreamSizeBytes (512000), and an
// in-memory string (FMOD_OPENMEMORY) for everything smaller, which is
// every shipped asset. decodeMemory() borrows the caller's buffer for
// the duration of the call only.
//
// Output is always interleaved signed 16-bit PCM, ready for
// OpenALBackend::Buffer::loadPcm(decoded.openALFormat(), decoded.data(),
// decoded.byteCount(), decoded.sampleRate). The callers are
// OpenALBackend::Buffer::decodeFile()/decodeMemory(), which the
// neutral SoundBackend implementation in OpenALBackend.cpp reaches
// from createSoundFromMemory()/createStreamFromFile() -- so this is
// on the live asset-load path, not a nucleus waiting for wiring.
// docs/linux-audio.md describes the whole chain and its limits.
//
// Error model, same as OpenALBackend: bool plus a human-readable error
// string. Unsupported/corrupt input, an MP3 on a libsndfile build
// without MP3 support, an empty file, too many channels and over-cap
// files all fail with the cause named and the output cleared. No
// operation returns silent/empty PCM pretending the file loaded.
//
// Limits, stated plainly (docs/linux-audio-decode.md has the long
// version): whole-file decoding only, capped by DecodeOptions::
// maxPcmBytes and checked while reading; there is no streaming pump
// yet, so a long file over the cap fails clearly instead of being
// streamed the way FMOD_CREATESTREAM did. No resampling (OpenAL does
// it), no loop points or metadata (no caller reads them).

#include <cstddef>
#include <string>
#include <vector>

#include "OpenALBackend.h"

namespace RBX {
namespace Soundscape {
namespace AudioDecode {

// One decoded sound: interleaved signed 16-bit PCM.
struct DecodedPcm
{
    std::vector<short> samples; // interleaved by channel
    int channels;               // 1 (mono) or 2 (stereo) on success
    int sampleRate;             // Hz, as stored in the file

    DecodedPcm() : channels(0), sampleRate(0) {}

    void clear()
    {
        samples.clear();
        channels = 0;
        sampleRate = 0;
    }

    bool empty() const { return samples.empty() || channels <= 0; }
    long long frames() const
    {
        return channels > 0
            ? static_cast<long long>(samples.size()) / channels : 0;
    }
    std::size_t byteCount() const { return samples.size() * sizeof(short); }
    const void* data() const
    {
        return samples.empty() ? NULL : static_cast<const void*>(&samples[0]);
    }
    double durationSeconds() const
    {
        return sampleRate > 0
            ? static_cast<double>(frames()) / sampleRate : 0.0;
    }
    // The OpenALBackend format loadPcm() expects for this PCM. Only
    // meaningful on success (channels is 1 or 2 then; anything else
    // was rejected or downmixed during decoding).
    OpenALBackend::PcmFormat openALFormat() const
    {
        return channels == 2 ? OpenALBackend::PcmStereo16
                             : OpenALBackend::PcmMono16;
    }
};

struct DecodeOptions
{
    // Hard cap on decoded PCM size, enforced incrementally while
    // reading so a crafted header cannot force a giant allocation.
    // 256 MiB is roughly 25 minutes of stereo 44.1 kHz; shipped assets
    // decode to well under 1 MiB. Over-cap input is an error naming
    // the missing streaming path, never a truncated "success".
    std::size_t maxPcmBytes;
    // Average all channels into mono. Required to use a stereo (or
    // wider) asset as a 3D source, since OpenAL only spatialises
    // mono, and the only way files with >2 channels decode at all
    // (OpenAL core buffers are mono/stereo).
    bool downmixToMono;

    DecodeOptions()
        : maxPcmBytes(256u * 1024u * 1024u), downmixToMono(false) {}
};

// Decode a whole file / memory buffer into out. On failure out is
// cleared and error says why. A leading "<roblox" model file is
// rejected as "sound format invalid", mirroring Sound.cpp: both MP3
// and Ogg containers allow arbitrary data before a sync word, and
// libsndfile's parser skips leading garbage just like FMOD's did.
bool decodeFile(const char* path, DecodedPcm& out, std::string& error,
                const DecodeOptions& options = DecodeOptions());
bool decodeMemory(const void* data, std::size_t size, DecodedPcm& out,
                  std::string& error,
                  const DecodeOptions& options = DecodeOptions());

// Runtime truth about the linked libsndfile, for diagnostics and for
// the Phase 19/83 packaging checks: MP3 is a build-time option of
// libsndfile even in >= 1.1.0, so the version alone does not prove
// the 97 shipped MP3s will decode. libsndfileSupportsMp3() enumerates
// the library's major formats instead of guessing from the version.
bool libsndfileSupportsMp3();
std::string libsndfileVersion();

} // namespace AudioDecode
} // namespace Soundscape
} // namespace RBX
