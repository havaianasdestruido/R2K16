# R2K16 on Linux — audio decoding decision (Phases 15–16)

Status: **decision + decoder layer, not yet wired into `SoundService`.**
Audited on 2026-12-31 by reading `linux-main` @ `d030cb18` through the
GitHub API (no clone, no checkout, no build of this repo). This document
is the decode half of the Phase 15 audio decision recorded as an input in
`docs/linux-dependencies.md` (OpenAL Soft backend, libsndfile preferred
as the decoder, "the exact asset formats in `content/` must be
inventoried in Phase 15 before choosing"). That inventory is below; it
changes the version floor, so read it before packaging.

Note on naming: `PHASES.md` Phase 15 asks for the backend decision in
`docs/linux-audio.md`. That file does not exist yet and is not created
here — this file covers only decoding. Whoever closes Phase 15 should
either write `linux-audio.md` pointing here or fold this in; the gate
should not be marked done on this file alone.

## What the engine actually loads (evidence)

### Shipped assets: MP3, plus two WAVs

Listing `content/` on `linux-main` @ `d030cb18`:

| Directory | Files | Formats | Total size | Largest file |
|---|---|---|---|---|
| `content/sounds/` | 97 | **97 × `.mp3`** | 1,095,062 bytes | `action_falling.mp3`, 134,063 bytes |
| `content/music/` | 2 | 2 × `.wav` (`bass.wav`, `ufofly.wav`) | 40,822 bytes | `ufofly.wav`, 34,442 bytes |

No `.ogg`, `.flac`, `.opus` or `.aiff` asset ships in the repo. Any
decoder that cannot decode MP3 cannot play 97 of the 99 shipped sounds,
including the stock/UI/footstep set. That single fact decides most of
this document.

### Loading code: content-id driven, no extension whitelist

`App/util/Sound.cpp`, `Sound::tryLoad`, is the only sound loading path:

- The asset is a `SoundId`/`ContentId` resolved through
  `ContentProvider` — user-uploaded audio (`rbxassetid://…`) reaches the
  same code as shipped assets, so the format set is not closed by
  `content/`. There is **no extension check anywhere in the path**;
  FMOD sniffs the container from the bytes.
- A comment in that file names the containers expected in the wild:
  "both ogg and mp3 containers allow mostly arbitrary data before a
  sync word" (the reason for the `<roblox` model-file guard,
  `isFileModel`/`isMemModel`, which rejects a model/plugin file
  disguised as audio before FMOD can skip to a sync word inside it).
- Files of `DFInt::MinSoundStreamSizeBytes` (512,000 bytes) or more are
  opened with `FMOD_CREATESTREAM` from a filename; everything smaller
  is fetched as an in-memory string and opened with `FMOD_OPENMEMORY`
  (`FMOD_CREATESOUNDEXINFO.length`). All 99 shipped assets are far below
  the streaming threshold, so **the memory path is the common case** and
  a decoder that only opens filenames would miss it.
- `App/util/SoundService.cpp` / `SoundChannel.cpp` contain no format
  logic at all: stock sounds are `SoundChannel`s keyed by `SoundType`,
  and everything else is FMOD calls. `App/CMakeLists.txt` lists the five
  sound sources with no decoder dependency.

So the real requirement is: **sniff-decode MP3 and WAV for certain, Ogg
Vorbis for user content, from both a file and a memory buffer**, produce
interleaved PCM for `OpenALBackend::Buffer::loadPcm` (mono/stereo,
8/16-bit; `App/util/Linux/OpenALBackend.h`), and fail loudly — never
with silence — on anything else.

## Decision: system libsndfile, version floor 1.1.0

**Use the distro libsndfile** (`libsndfile1-dev` / `libsndfile` /
`libsndfile-devel`, already in the Phase 19 draft package list in
`docs/linux-dependencies.md`), discovered by `cmake/Modules/SndFile.cmake`,
with the decoder in `App/util/Linux/AudioDecode.{h,cpp}`.

- It covers the inventoried set in one dependency: WAV and (since
  **1.1.0**, 2022) MP3, plus FLAC, Ogg Vorbis and Opus for user content.
  It sniffs content rather than trusting extensions, matching the FMOD
  behaviour `Sound::tryLoad` relies on.
- **The 1.1.0 floor is not optional.** libsndfile before 1.1.0 has no
  MP3 support at all, and MP3 is 97/99 shipped assets. A build against
  1.0.x would configure, link, and then fail on essentially every stock
  sound — exactly the fake-success this port keeps refusing.
  `SndFile.cmake` therefore fails configure when it can see a version
  below 1.1.0, and warns when it cannot determine the version.
- Even ≥ 1.1.0 is not a guarantee: MP3 support is a build-time option
  of libsndfile (it needs mpg123/lame at libsndfile build time), so a
  distro could ship 1.2.x without it. The decoder therefore probes the
  linked library at runtime (`AudioDecode::libsndfileSupportsMp3()`,
  via `SFC_GET_FORMAT_SUBTYPE` enumeration, not a version guess) and an
  MP3 that fails to open on such a build gets an error naming that
  cause instead of a bare "unrecognised format".
- Licence: LGPL-2.1-or-later, dynamically linked from the system, same
  posture as OpenAL Soft; distro-package and arm64 friendly, no vendored
  binary, CI can install it. That is the `PHASES.md` system-library
  policy applied as written.
- Output is always interleaved signed 16-bit PCM (`sf_readf_short`),
  which is what `Buffer::loadPcm(PcmMono16/PcmStereo16, …)` consumes;
  no float path is exposed because OpenAL core buffers here are 8/16-bit
  and a second format would be dead code until a caller needs it.

### Alternatives rejected

- **Vendored single-file decoders** (dr_mp3/dr_wav, stb_vorbis, minimp3):
  no single one covers MP3 + WAV + Ogg; the honest version is two or
  three vendored parsers of untrusted user audio to maintain and audit
  forever, against the system-library policy, to save one distro
  package that Phase 19 already lists. Rejected.
- **SDL_mixer as decoder only**: already rejected as the backend in
  `docs/linux-dependencies.md` (2D positional model, no DSP parity);
  linking it just to decode while OpenAL plays would keep two audio
  stacks and its decode-to-`Mix_Chunk` model fits neither the memory
  path nor streaming. Rejected.
- **FFmpeg/libav**: decodes everything, at the cost of a large,
  fast-moving dependency surface (and codec licensing questions) for a
  job one small library does. Rejected as disproportionate.
- **mpg123 + libvorbisfile + hand-rolled WAV**: three dependencies and
  three error models to reassemble what libsndfile already is.
  Rejected.
- **No decoder / WAV only**: plays 2 of 99 shipped sounds. That is a
  stub pretending to be a backend. Rejected explicitly.

## Decoder contract (`App/util/Linux/AudioDecode.{h,cpp}`)

- `decodeFile(path, …)` and `decodeMemory(data, size, …)` — the two
  shapes `Sound::tryLoad` needs (stream-threshold file vs
  `FMOD_OPENMEMORY` string). Memory decoding uses libsndfile's virtual
  IO (`sf_open_virtual`); the caller's buffer is borrowed, not copied,
  and must outlive the call only.
- The `<roblox` model guard from `Sound.cpp` is replicated in both
  entry points: libsndfile's MP3 parser also skips leading garbage to a
  sync word, so without the guard a disguised model file could decode
  here exactly as it could in FMOD. Error text matches the engine's
  "sound format invalid".
- Success fills a `DecodedPcm` (interleaved `short` samples, channels,
  sample rate, frames/duration, and `openALFormat()` mapping onto
  `OpenALBackend::PcmFormat`). Failure returns `false`, clears the
  output (no partial PCM), and sets a human-readable error that names
  the cause: unsupported/corrupt format (with the libsndfile message),
  MP3-on-a-build-without-MP3, empty file, too many channels, or too
  large.
- **Channels:** OpenAL core spatialises mono and plays stereo; a file
  with more than 2 channels is an error unless the caller asks for
  `downmixToMono`, which averages all channels (also the way to make a
  stereo asset usable as a 3D source, since OpenAL only spatialises
  mono — the FMOD path had the same practical constraint).
- **Size cap:** whole-file decoding is capped (default 256 MiB of PCM,
  caller-adjustable) and checked incrementally while reading, so a
  crafted header cannot force a giant allocation. Exceeding the cap is
  an error that says streaming is not implemented yet — see limits.
- Nothing here is called by `SoundService` yet, and
  `OpenALBackend::Buffer::decodeFile` still fails loudly: wiring
  decode → `loadPcm` belongs with the Phase 16 header abstraction that
  removes `FMOD::` types from `SoundService.h`/`Sound.h`/
  `SoundChannel.h`/`SoundEffect.h`. This layer is the nucleus that
  wiring will call, in the same sense as the OpenAL backend core.

## Limits, stated plainly

- **No streaming.** FMOD streams files ≥ 512,000 bytes
  (`MinSoundStreamSizeBytes`); this decoder always decodes whole files
  into memory, capped as above. Long user music will either fit under
  the cap or fail with a clear error until a queued-buffer pump exists
  (Phase 16 follow-up, shared with the OpenAL backend's own streaming
  gap). Shipped assets are unaffected (largest is 134,063 bytes).
- **Format coverage is whatever the linked libsndfile was built with.**
  WAV/FLAC/Ogg/Opus/MP3 are expected; anything else (AAC/M4A, WMA,
  MIDI, tracker modules — all things FMOD could open) fails with an
  unsupported-format error. If user content turns out to need AAC, that
  is a new decision, not a silent gap.
- **No resampling, no loop points, no metadata.** Sample rate is passed
  through to OpenAL, which resamples; libsndfile loop points
  (`SF_LOOP_INFO`) and tags are not surfaced because no current caller
  reads them (`SoundChannel` loops whole buffers).
- **Seek/offset** (`SoundChannel` time position) is a playback concern
  on the OpenAL source, not a decode concern; random access into a
  decoded buffer is trivial once PCM exists.
- Build integration is deliberately not in this change set: the root
  `CMakeLists.txt` and `App/util/Linux/CMakeLists.txt` wiring
  (`include(SndFile)`, link list, adding `AudioDecode.cpp` to the
  `SoundOpenAL` OBJECT library) is handed to the coordinator as an exact
  snippet, so this layer compiles only once that lands. Until then the
  translation unit is empty off Linux / without
  `RBX_AUDIO_DECODE_SNDFILE`, like the OpenAL backend core.
