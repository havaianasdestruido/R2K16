# PROJECT _R2K16_

This is a MODDED fork of Roblox from 2016 with its source code. The base used is from git.rip, from https://git.rip/exconfidential/roblox/roblox.

***R2K16*** aims to adjust, adapt and polish the engine in a way it can be compared to the modern ROBLOX STUDIO engine.

***R2K16*** is being made by @havaianasdestruido ([https://github.com/havaianasdestruido](https://github.com/havaianasdestruido)), aka. PatoFlamejanteTV/UltimateQuack.

***TIP: IF YOU WANT TO SEE OTHER REUPLOADS/FORKS OF ROBLOX'S SOURCE CODE, USE THIS SEARCH: [https://github.com/search?q=%22RenderJob%3A%3ARenderJob%28RBX%3A%3AViewBase*+v%2C+Marshaller*+m%29%22&type=code](https://github.com/search?q=%22RenderJob%3A%3ARenderJob%28RBX%3A%3AViewBase*+v%2C+Marshaller*+m%29%22&type=code)***

> [https://github.com/search?q=%22DeserializedChangePropertyItem%3A%3ADeserializedChangePropertyItem%28%29%22&type=code](https://github.com/search?q=%22DeserializedChangePropertyItem%3A%3ADeserializedChangePropertyItem%28%29%22&type=code) seems good too.

## Documentation

The project website is published to GitHub Pages at <https://pato.is-a.dev/R2K16/>:

- **Primary webpage** (`/R2K16/`) — built with [Jekyll](https://jekyllrb.com/) from the [`site/`](site/) folder.
- **Docs** (`/R2K16/docs/`) — built with [Docusaurus](https://docusaurus.io/) from the [`website/`](website/) folder. It covers the engine architecture, every module in the repository, build guides and reference material.

Both are built and deployed together by [`.github/workflows/docs-deploy.yml`](.github/workflows/docs-deploy.yml) on every push to `main` touching `site/` or `website/` (Pages must be set to *Source: GitHub Actions* in the repository settings).

Run the docs locally:
```sh
$ cd website
$ npm install
$ npm start
```
Then open http://localhost:3000 (the docs themselves live in `website/docs/`).

Run the primary webpage locally:
```sh
$ cd site
$ jekyll serve
```
Then open http://localhost:4000/R2K16/.

## Warning(s)

### From now, im going to accept pull requests to fixes/PRs
### In case building dont work/Theres any error with images (.png, .svg, etc.), make an `Issue` and i will revert `[ImgBot] Optimize images`

## Build

> **Linux:** native Linux support is being built on the `linux-main` branch, phase by phase — see [`PHASES.md`](PHASES.md) (Phase 0 is the plan, Phase 100 is the native-performance release gate). The instructions below are the Windows build.

You will need the following to compile, for Windows:
- Visual Studio 2019
- Visual Studio 2015 build tools (v140_xp)

### Boost
1. Run `bootstrap.bat` in `Library/boost/`. Edit the paths in `build_boost.bat` to correspond to where you are keeping this repository, and run `build_boost.bat`
2. Congratulations! You've built boost.

### Qt
1. This is where the necessity of the Visual Studio 2015 build tools becomes apparent. You will need to open the VS2015 x86 Native Tools Command Prompt (search VS2015 in your Start Menu.)
2. Set your current directory to this repositorys Library/Qt folder.
3. Run the following command, substituting "${path}" for where you are keeping this repository.
```sh
$ ./configure -make nmake -platform win32-msvc2015 -prefix ${path}\Library\Qt -opensource -confirm-license -opengl desktop -nomake examples -nomake tests -webkit -xmlpatterns
```
4. Example command if I kept the repository in `D:\Roblox\Source`:
```sh
$ ./configure -make nmake -platform win32-msvc2015 -prefix D:\Roblox\Source\Library\Qt -opensource -confirm-license -opengl desktop -nomake examples -nomake tests -webkit -xmlpatterns
```
5. That will configure everything. Once it is finished, run `nmake`. If you get an error for `rc` not being recognized, add your SDK to PATH.
6. It should eventually stop and break somewhere, but by that time, you will have all the libraries you need.
7. Congratulations! You *partially* compiled Qt.

### Main Roblox projects
Simply open up Roblox.sln and build. Everything listed as able to compile will compile, unless you're doing something wrong.

## Libraries
Library names suffixed with an asterisk (\*) denote a library that is currently out of date.

- Boost v1.74.0
- libcurl v7.71.0
- zlib v1.12.11
- SDL v2.0.12
- VMProtect v2.1.3 \*
- cpp-netlib v0.13.0-final
- Mesa v7.8.1 \*
- xulrunner-sdk v1.9.0.11.en-US.win32.sdk \*
- glsl-optimizer \*
- hlsl2glsl \*
- cabsdk \*
- Windows/DirectX SDK
- w3c-libwww v5.4.2
- Qt 4.8.5 \*

## Extras
This is a complete and comprehensive list of all the major changes made to the original source code.

_Checklist last reviewed against the commit history on 2026-12-31. Items implemented in November 2026 are marked from their commits; several of those commits note they were not compiled on a native Windows toolchain, so a checked box means "implemented", not "verified in a full build"._

- [x] Added all the "Contrib" libraries (see above)
- [ ] Fix all the "issues" and stuff scanned by Github ![](.github/res/img/security.png) located at `res/gh_alerts.csv` (575 rows in the 2026-10-16 audit: 565 open, 10 fixed; the actionable first-party findings were hardened on 2026-11-03, vendored trees and tracked binaries remain).
- [x] Security audit and first-party hardening pass (`audit-report-2026-10-16.md`)
- [x] Performance pass: quadratic work removed from streaming/joint detection, ref-count overhead cut in hot loops (`performance-review-2026-11-02.md`)
- [x] Documentation site (Jekyll primary page + Docusaurus docs) with auto-generated codebase reference, deployed to GitHub Pages
- [x] Mirror to Codeberg on every push to `main`

![](.github/res/img/security2.png)

Generated by those workflows:

![](.github/res/img/security3.png)
- [ ] Able to compile, and run successfully all projects
	- [x] App
	- [x] AppDraw
	- [x] Network
	- [x] RCCService
	- [x] Base
	- [x] boost.static
	- [x] boost.test
	- [x] GfxBase
	- [x] RbxG3D
	- [x] graphics3D
	- [x] RbxTestHooks
	- [ ] Base.UnitTest
	- [ ] App.UnitTest
	- [x] RobloxStudio
	- [x] Log
	- [x] WindowsClient
	- [ ] RobloxTest
	- [x] GfxCore
	- [x] GfxRender
	- [x] CSG
	- [x] App.BulletPhysics
	- [ ] CoreScriptConverter2
	- [ ] Microsoft.Xbox.GameChat
	- [ ] Microsoft.Xbox.Samples.NetworkMesh
	- [ ] XboxClient
	- [ ] Bootstrapper
	- [ ] BootstrapperClient
	- [x] RobloxProxy
	- [x] NPRobloxProxy
	- [ ] BootstrapperQTStudio
	- [ ] BootstrapperRCCService
	- [ ] RCCServiceArbiter
	- [x] RobloxModelAnalyzer
	- [ ] Extract RbxDebug source files from bin/obj files
	- [ ] MacClient
	- [ ] RobloxMac
	- [ ] Android
	- [ ] iOS
- [ ] Backported features
	- [ ] Studio dark theme
	- [ ] Constraints
	- [ ] Sound.PlaybackSpeed
	- [ ] ScreenGui.Enabled
	- [ ] ScreenGui.DisplayOrder
	- [ ] Atmosphere
	- [ ] Instance
		- [x] Wait
		- [x] Connect
		- [x] GetPropertyChangedSignal
	- [ ] AnimationTrack.Looped
	- [x] Color3uint8
	- [x] Sky
		- [x] SunAngularSize
		- [x] MoonAngularSize
		- [x] SunTextureId
		- [x] MoonTextureId
	- [x] Lighting
		- [x] ClockTime
	- [ ] Post Processing
		- [x] MSAA
			- [ ] AASamples
		- [ ] BloomEffect
		- [x] BlurEffect
		- [ ] ColorCorrectionEffect
		- [ ] SunRaysEffect
		- [ ] Attempt a backport of the 2015 1x1 stud voxel shadow FIB prototype (demo [here in 2015,](https://www.youtube.com/watch?v=z5TmqDtpwSM) and [here in 2014](https://www.youtube.com/watch?v=Y9-KDzMasjg))
	- [ ] TextSize
	- [x] Easier to read debug stat GUIs
	- [x] LayerCollector.ResetOnSpawn
	- [x] "Oof" sound in volume slider
	- [ ] Smooth camera scrolling
	- [ ] Color3
		- [x] Color3.fromRGB
		- [ ] Color3.fromHSV
		- [ ] Color3.toHSV
	- [ ] Instance:GetDescendants()
	- [ ] MeshPart
	- [ ] Terrain
		- [ ] WaterReflectance
		- [ ] MaterialColors
		- [ ] New 2020 materials
	- [ ] Sound effects
		- [ ] FlangeSoundEffect
		- [x] SoundEffect (base class: `Enabled`, `Priority`)
		- [ ] SoundGroup
		- [ ] PitchShiftSoundEffect
		- [ ] ChorusSoundEffect
		- [ ] CompressorSoundEffect
		- [ ] TremoloSoundEffect
		- [ ] ReverbSoundEffect
		- [x] DistortionSoundEffect
		- [ ] EchoSoundEffect
		- [ ] EqualizerSoundEffect
	- [ ] ScreenGui.IgnoreGuiInset
	- [ ] TextBox
		- [ ] TextBox.CursorPosition
		- [ ] TextBox.SelectionStart
		- [ ] Home / End key compatibility with this
	- [ ] New Developer Console
	- [ ] Team
		- [ ] Player.Team
		- [ ] Team:GetPlayers()
		- [ ] Team.PlayerAdded
		- [ ] Team.PlayerRemoved
	- [ ] Particle visibility
		- [ ] ForceField.Visible
		- [ ] Explosion.Visible
	- [ ] Decal.Color3
	- [ ] ClickDetector
		- [ ] ClickDetector.RightMouseClick
		- [ ] ClickDetector.CursorIcon
	- [ ] HttpService headers in HttpService:GetAsync and HttpService:PostAsync
	- [ ] Humanoid.FloorMaterial
- [ ] New features
	- [x] WaterWave{Size|Speed} can be in the range of -FLT_MIN to FLT_MAX
	- [ ] TextBox text selection
	- [ ] Bring back SafeChat (Studio Settings -> Game Options -> ShowSafeChatButton)
	- [ ] `int64`
	- [ ] Unicode/UTF8
	- [ ] 64-bit support
	- [ ] Compile as VC++ 2019
	- [x] Uncap friction
	- [ ] Lua 5.3 (or, port over the Lua 5.3 utf8 library)
	- [ ] Unlock TextureTrail
	- [x] Uncap PlayerGui:SetTopbarTransparency
	- [ ] Mesh format version 3.00 support
	- [ ] Color3.toRGB
	- [ ] Standalone game exporting
    - [ ] FPS uncapping
    - [ ] Linux support (in progress on `linux-main`, see `PHASES.md`)
- [ ] Bug fixes
	- [ ] DirectX
		- [x] DirectX 9 [ text render bug ] [ fixed, apparently never existed in first place ]
		- [ ] DirectX 11 [ not initializing ]
	- [x] SDL Windows Key
	- [x] Keyboard Shortcuts
	- [x] Chat output being smaller upon minimize

**Graphics & Rendering:**
- [ ] Implement modern graphics pipeline (DirectX 12 / Vulkan support)
- [ ] Add real-time ray tracing capabilities
- [ ] Enhance particle effects system
- [ ] Implement dynamic environment mapping
- [ ] Add support for PBR (Physically Based Rendering) materials

**Networking:**
- [ ] Implement dedicated server architecture improvements
- [ ] Add WebSocket support for cross-platform communication
- [ ] Enhance bandwidth optimization algorithms
- [ ] Add peer-to-peer networking fallback
- [ ] Implement improved latency compensation

**Physics:**
- [ ] Upgrade Bullet Physics to latest version
<!--- [ ] Add soft-body physics simulation
- [ ] Implement ragdoll physics systems
- [ ] Add water/fluid simulation -->
- [ ] Enhance collision detection performance

**Performance & Optimization:**
- [ ] Add advanced profiling tools (beyond microprofile)
- [ ] Implement memory pooling and optimization
- [ ] Add LOD (Level of Detail) systems
- [ ] Implement shader caching
- [ ] Add multi-threaded rendering support

**Platform Support:**
- [ ] Modernize Android client
- [ ] Improve iOS client performance
- [ ] Add web/WebGL support
- [ ] Enhance VR/AR capabilities

### Sound effects

`DistortionSoundEffect` can be parented directly to a `Sound`. Its `Level`
(default `0.75`, clamped to `0–1`) and inherited `Enabled` and `Priority`
properties can be changed while the sound is playing. Multiple effects on a
sound are ordered by priority (higher values first). Effects are processed
locally by FMOD; servers with sound disabled still retain and replicate their
properties. `SoundGroup` routing and the other effect types are not yet
implemented.

For a quick Studio check, play a looping sound with a `DistortionSoundEffect`
child, change its `Level`, toggle `Enabled`, and remove/re-add the effect while
the sound is playing. The `SoundEffectTests` suite also covers properties,
cloning, and FMOD DSP creation and updates with the no-sound output.


