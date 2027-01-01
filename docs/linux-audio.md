# Linux audio: how a sound asset becomes audible

Status: decode is wired into the OpenAL backend (wave 7). Before this,
`SoundService` opened OpenAL on Linux but every asset load failed
loudly at the decode step, because OpenAL plays PCM and decodes
nothing and nobody called the libsndfile decoder that already
existed. Now the chain below runs end to end. What is still missing
is listed at the end, plainly.

## The chain

```
Sound::tryLoad (App/util/Sound.cpp)
  file >= MinSoundStreamSizeBytes (512000)
      -> SoundBackend::System::createStreamFromFile(path, is3D)
  otherwise (every shipped asset)
      -> SoundBackend::System::createSoundFromMemory(data, size, is3D)
            |
            v   App/util/Linux/OpenALBackend.cpp (SoundBackend impl)
  OpenAlBuffer::decodeFile / decodeMemory   (is3D -> downmixToMono)
            |
            v
  OpenALBackend::Buffer::decodeFile / decodeMemory
            |
            v   App/util/Linux/AudioDecode.cpp
  AudioDecode::decodeFile / decodeMemory    (system libsndfile)
      -> interleaved signed 16-bit PCM, container sniffed from bytes
            |
            v
  OpenALBackend::Buffer::loadPcm(format, data, bytes, sampleRate)
      -> alBufferData; Source (channel) attaches and plays it
```

No new dependency and no build change were needed for the wiring:
`cmake/Modules/OpenAL.cmake` selects the backend,
`cmake/Modules/SndFile.cmake` finds system libsndfile (>= 1.1.0 for
MP3; configure fails without it when OpenAL is selected) and defines
`RBX_AUDIO_DECODE_SNDFILE`, `App/util/Linux/CMakeLists.txt` already
compiled `AudioDecode.cpp` into the `SoundOpenAL` OBJECT library,
and the root `CMakeLists.txt` already put that library plus
`RBX_OPENAL_LINK_LIBRARIES` / `RBX_SNDFILE_LINK_LIBRARIES` on the
`roblox` target. The missing piece was only the call.

Formats are whatever the linked libsndfile was built with, sniffed
from the bytes exactly as FMOD did (no extension whitelist; user
audio arrives by ContentId). In practice: MP3 (97 of the 99 shipped
sounds in `content/sounds/`), WAV (the 2 in `content/music/`), and
usually FLAC / Ogg Vorbis / Opus for user content. MP3 is a
build-time option of libsndfile even at >= 1.1.0; a build without it
fails MP3 loads with an error naming that cause and the library
version (`AudioDecode::libsndfileSupportsMp3()` probes the linked
library, it does not guess from the version string). A leading
`<roblox` model file is rejected as "sound format invalid", mirroring
`Sound.cpp`, because MP3/Ogg parsers skip leading garbage.

## 3D means mono

OpenAL only spatialises mono sources; a stereo buffer plays
head-locked whatever position the source has. So assets created with
`is3D` are downmixed to mono during decode (channels averaged, not
summed, to avoid clipping), and 2D assets keep their stereo. A
>2-channel asset on the 2D path is retried once downmixed to mono
instead of failing: OpenAL core buffers have no layout for it, and
playing it mono beats not playing it. The retry only happens when
AudioDecode's error is the channel-count one, so corrupt or
over-cap input is not decoded twice just to fail again.

## "Stream" decodes the whole file, with a cap

`createStreamFromFile` is not streaming yet. There is no
queued-buffer pump, so the file is decoded entire into one OpenAL
buffer, under `AudioDecode::DecodeOptions::maxPcmBytes` (256 MiB of
decoded PCM, enforced while reading so a crafted header cannot force
a giant allocation). That is roughly:

| format              | cap reached at |
|---------------------|----------------|
| stereo 44.1 kHz     | ~25 minutes    |
| stereo 48 kHz       | ~23 minutes    |
| mono 44.1 kHz       | ~50 minutes    |

Memory cost while loading is the decoded PCM plus OpenAL's copy of
it; the decoded copy is freed when the call returns. A file over the
cap fails with the missing streaming pump named as the cause. It is
never truncated and reported as success.

Lifting the cap needs a real pump: keep the libsndfile handle alive
per buffer, queue several OpenAL buffers, refill processed ones from
the backend update path, and define loop/seek/end semantics against
`SoundChannel`'s polling (`Channel::pollEnded`). That is a separate
piece of work; nothing in the current code pretends it exists.

## Errors

Every step returns bool plus a human-readable `lastError()`; nothing
reports success for work it did not do. In particular:

- system not open, empty memory buffer, empty path: named, no decode
  attempted;
- corrupt/unsupported/empty audio: libsndfile's error, with the
  no-MP3-support case called out separately (see above);
- over-cap file: the cap and the missing streaming pump are named;
- a build of `OpenALBackend.cpp` without `RBX_AUDIO_DECODE_SNDFILE`
  (only possible outside the CMake wiring above, which defines it
  whenever OpenAL is selected): `decodeFile`/`decodeMemory` fail
  loudly naming the missing define instead of returning silence.

`Sound::tryLoad` already surfaces backend failures through
`SoundService::checkBackendResult`, so these messages reach the
output log with the asset id.

## Still not implemented (fails loudly, not faked)

- Reverb (`SoundService::ReverbType` other than NoReverb) and
  distortion (`DistortionSoundEffect`): need OpenAL EFX effect slots
  and tuning against the FMOD presets.
- Custom DSP descriptions: FMOD-specific by definition.
- Channel priority for long sounds, CPU/memory stats, FMOD-style
  version word: no OpenAL equivalent; callers log and continue.
- Pitch 0: OpenAL pitch must be positive, so `setFrequencyHz(0)`
  fails instead of clamping to an audible pitch nobody asked for.
- True streaming (above), loop points and metadata from the file:
  no caller reads them today.

## Verification status

Build pendente declarado: this wiring was prepared and reviewed by
reading against `linux-main` at `bcb7f878`; no R2K16 build was run
for it (the preparation environment had neither OpenAL Soft nor
libsndfile development files, and executing the repo code there was
blocked). First real check once a Linux build exists:

1. Launch Studio/a place with a stock sound (MP3, memory path):
   it should be audible, positioned in 3D, with working
   volume/pitch/loop.
2. A stereo asset used as a 3D sound: audible and spatialised
   (mono downmix), not head-locked.
3. A file at/above 512000 bytes (stream path): audible whole-file,
   `lengthMs`/`defaultFrequency` sane.
4. A corrupt file and a `<roblox` model file as a sound: clear
   error in the log, no crash, no silent buffer.
5. `RBX_AUDIO_BACKEND=none` configure: unchanged silent build, no
   libsndfile searched.
