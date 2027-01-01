# Linux audio: how a sound asset becomes audible

Status: decode is wired into the OpenAL backend (wave 7) and the
stream path is a real streaming pump (wave 8). Before wave 7,
`SoundService` opened OpenAL on Linux but every asset load failed
loudly at the decode step, because OpenAL plays PCM and decodes
nothing and nobody called the libsndfile decoder that already
existed. Wave 7 wired whole-file decode under a 256 MiB PCM cap;
wave 8 replaced that cap on the file path with queued-buffer
streaming. What is still missing is listed at the end, plainly.

## The chain

```
Sound::tryLoad (App/util/Sound.cpp)
  file >= MinSoundStreamSizeBytes (512000)
      -> SoundBackend::System::createStreamFromFile(path, is3D)
  otherwise (every shipped asset)
      -> SoundBackend::System::createSoundFromMemory(data, size, is3D)
            |
            v   App/util/Linux/OpenALBackend.cpp (SoundBackend impl)
  memory: OpenAlBuffer::decodeMemory (is3D -> downmixToMono)
  stream: OpenAlBuffer::openStream   (probe only, no PCM held)
            |
            v   App/util/Linux/AudioDecode.cpp (system libsndfile)
  memory: AudioDecode::decodeMemory -> whole PCM -> Buffer::loadPcm
  stream: per channel, AudioDecode::StreamReader stays open and
          the pump queues 4 x 16384-frame chunks into OpenAL
          buffers, refilled from System::update() every
          SoundService step
      -> interleaved signed 16-bit PCM, container sniffed from bytes
```

No new dependency and no build change were needed for either
wiring: `cmake/Modules/OpenAL.cmake` selects the backend,
`cmake/Modules/SndFile.cmake` finds system libsndfile (>= 1.1.0 for
MP3; configure fails without it when OpenAL is selected) and defines
`RBX_AUDIO_DECODE_SNDFILE`, `App/util/Linux/CMakeLists.txt` already
compiled `AudioDecode.cpp` into the `SoundOpenAL` OBJECT library,
and the root `CMakeLists.txt` already put that library plus
`RBX_OPENAL_LINK_LIBRARIES` / `RBX_SNDFILE_LINK_LIBRARIES` on the
`roblox` target. The streaming pump uses only those same two
libraries.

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
AudioDecode's error is the channel-count one, so corrupt input is
not decoded twice just to fail again. This applies to both the
memory and the streaming path.

## Streaming: queued buffers, no PCM cap

`createStreamFromFile` no longer decodes the whole file. The asset
(`OpenAlBuffer`) only probes it: open with libsndfile, validate
channels/rate, read one 4096-frame proof chunk so corrupt or empty
input still fails at load, and record path, format and frame count.
No PCM is held and there is no `maxPcmBytes` cap on this path; a
file of any length streams.

Each playing channel opens its own `AudioDecode::StreamReader` on
that path -- the asset is shareable between `SoundChannel`s, a
decode position is not -- and queues decoded chunks into OpenAL
buffers: 4 buffers x 16384 frames, about 0.37 s per buffer at
44.1 kHz, about 1.5 s queued, about 256 KiB of PCM per stereo
channel. `System::update()`, which `SoundService::step` already
calls every step, is the pump: it unqueues processed buffers,
refills them from the decoder, and requeues them. Decode cost per
step is bounded by the buffers that actually finished (at most the
whole queue per channel after a long hitch); there is no extra
thread, so decode happens on the update/job thread like the rest
of the backend.

Semantics, against `SoundChannel`'s expectations:

- **Loop** is manual. `AL_LOOPING` does not loop queued buffers, so
  it stays off and the fill path wraps the decoder at EOF inside
  the chunk being filled: the loop point is gapless, including a
  file shorter than one chunk (several wraps per buffer). Turning
  loop on after EOF buffers are already queued still loops (the
  pump rewinds instead of draining). Turning it off after wrapped
  audio is already queued plays out that queued wrap -- at most
  the queue length, ~1.5 s -- before ending. For a format
  libsndfile cannot seek in, rewind reopens the file, so looping
  still works.
- **Seek** (`setPositionMs`) seeks the decoder first. If the
  format cannot seek there, the call fails with the cause named
  and the playing queue is untouched. On success the source stops,
  the queue drains, and refilling is immediate if it was playing,
  lazy at the next unpause if paused/ended. Position is taken
  modulo the length when the length is known, matching
  `SoundChannel`'s own fmod. Seek to 0 in a non-seekable format
  reopens the file; a non-zero seek there is a clear error, not a
  silent decode-and-discard of a possibly huge file.
- **Position** (`getPositionMs`) translates `AL_SAMPLE_OFFSET`
  (relative to the beginning of all queued buffers, OpenAL 1.1)
  through the per-buffer `(startFrame, frames)` records the pump
  keeps, and reports in `[0, length)`. That is the range
  `SoundChannel`'s loop detection -- raw position decreasing --
  and its fmod expect, so `Sound.Looped` / `DidLoop` behaviour is
  preserved. Pitch does not distort the reported position: it is
  frames consumed, not wall time. High pitch does consume the
  queue faster, so the underrun slack shrinks proportionally.
- **End** is EOF reached, every queued buffer processed, and the
  source stopped; `pollEnded()` then reports exactly once. A
  source that stopped because the queue ran dry before EOF
  (underrun: a hitch longer than the queued ~1.5 s) is not ended:
  the pump refills and restarts it, with a gap, not a restart from
  the beginning. Replaying an ended channel (the
  `setPositionMs(0)` + unpause path, or unpause alone) restarts
  from the beginning.
- **Length** (`lengthMs`) is the header frame count, or measured
  by seeking to the end at probe time when the header reports 0.
  If the container reports no count and is not seekable enough to
  measure, `lengthMs` fails loudly saying so; playback, loop and
  seek still work, and `SoundChannel` already treats a failed
  length as 0. A header count that lies is corrected in the
  channel once EOF is actually reached (position/loop math uses
  the real total from then on); the asset length may still show
  the header value.
- The file is reopened per channel at play time. If it has
  vanished since load, `play()` fails loudly; if it was replaced
  by a different format, play fails naming the change; same-format
  replacement plays the new content. Releasing a streaming asset
  does not cut off channels already playing it (they hold their
  own path/reader); it only stops new ones starting.

The memory path is unchanged: whole-buffer decode under
`AudioDecode::DecodeOptions::maxPcmBytes` (256 MiB of decoded PCM,
enforced while reading so a crafted header cannot force a giant
allocation). That cap now only guards inputs that arrive as a
memory buffer; anything `Sound::tryLoad` routes to a file streams
without it.

## Errors

Every step returns bool plus a human-readable `lastError()`; nothing
reports success for work it did not do. In particular:

- system not open, empty memory buffer, empty path: named, no decode
  attempted;
- corrupt/unsupported/empty audio: libsndfile's error, with the
  no-MP3-support case called out separately (see above); on the
  stream path this surfaces at load (probe + proof chunk), not at
  first play;
- a decode failure mid-stream: the pump records it,
  `System::update()` returns false once so `SoundService` logs it
  (not every frame), the queued tail plays out, and the channel
  then reports ended once for cleanup;
- a non-seekable seek, a vanished/changed stream file, an unknown
  stream length: named, as described above;
- a build of `OpenALBackend.cpp` without `RBX_AUDIO_DECODE_SNDFILE`
  (only possible outside the CMake wiring above, which defines it
  whenever OpenAL is selected): memory decode and stream open fail
  loudly naming the missing define instead of returning silence.
  `StreamReader` is linkable in that build (loud-failure stub), so
  the failure is a message, not a link error.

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
- Loop points and metadata from the file: no caller reads them
  today. Streaming from a memory buffer (as opposed to a file)
  also does not exist: memory assets decode whole under the cap,
  exactly as before.

## Verification status

Build pendente declarado: the wave-8 pump was prepared against
`linux-main` at `451d3c47` and exercised in a sandbox with
hand-written stub headers and deterministic fake OpenAL/libsndfile
implementations (queue-relative sample offset, processed buffers,
seek/EOF semantics), driving the public `SoundBackend` interface:
a 70M-frame stereo stream (280 MB of PCM, over the old cap) played
to the end with every frame uploaded once, gapless loop PCM
checked frame-for-frame against an independent pattern, seek
while playing/paused and modulo length, non-seekable loop via
reopen and clear seek failure with playback untouched, underrun
restart vs. real end, replay/stop, two channels on one asset at
independent positions, 3D and >2-channel downmix, load-time and
mid-stream corruption, unknown length, and the static memory path
unchanged -- 244 checks, AddressSanitizer/UBSan clean, no leaked
AL buffers/sources in the fake. That proves the state machine, not
the real libraries: the preparation environment had neither
OpenAL Soft nor libsndfile development files
(`pkg-config --modversion sndfile openal`: both not found), so no
R2K16 build and no link against the real libs has run. First real
checks once a Linux build exists:

1. Launch Studio/a place with a stock sound (MP3, memory path):
   audible, positioned in 3D, working volume/pitch/loop.
2. A stereo asset used as a 3D sound: audible and spatialised
   (mono downmix), not head-locked.
3. A file at/above 512000 bytes (stream path): audible,
   `lengthMs`/`defaultFrequency` sane, position advances and
   wraps when looped (`DidLoop` fires), seek via `TimePosition`
   lands where asked while playing and while paused.
4. A long file whose decoded PCM exceeds 256 MiB (e.g. >25 min
   stereo 44.1 kHz): plays past the old cap without the load
   failing, memory stays flat.
5. A short looped stream (<1.5 s): no audible gap or click at the
   loop point; a long hitch (breakpoint/suspend) produces a gap
   and resumes, not a restart or a spurious `Ended`.
6. A corrupt file and a `<roblox` model file as a sound: clear
   error in the log, no crash, no silent buffer.
7. `RBX_AUDIO_BACKEND=none` configure: unchanged silent build, no
   libsndfile searched.
