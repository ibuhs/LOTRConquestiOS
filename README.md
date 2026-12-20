# LOTRConquestiOS

**The Lord of the Rings: Conquest for Xbox 360, statically recompiled to native ARM64 for iOS with direct Metal rendering.**

ReXGlue translates the game's executable. The app reads levels, movies and sound from the player's own disc image. This repository contains the build scripts, host code and patches. Keep the image, generated sources, compiled app, signing material and shader recordings private.

## Contents

[Status](#status) · [How it works](#how-it-works) · [What you need](#what-you-need) · [Build](#build) · [Install and run](#install-and-run) · [Controls](#controls-hud-and-settings) · [Performance](#performance) · [Technical notes](#technical-notes) · [Repository layout](#repository-layout) · [License](#license)

## Status

The game runs at its own 30 FPS on an iPhone Duo and an M-series Mac. The phone was tested in one short session of just over two minutes. By script, all 15 campaign missions, Training and the 13 Instant Action maps were opened on the Mac and played for about two minutes each, without a crash. No mission was played to its end.

- Single player: Training, War of the Ring, Rise of Sauron and Instant Action. The game unlocks Rise of Sauron after the first campaign.
- Saving works, and the save loads after a restart.
- Xbox Live play is not available. The game answers that you must be signed in.

## How it works

```mermaid
flowchart LR
  ISO[Disc image] --> V[Verify and stage]
  V --> X[default.xex]
  X --> R[ReXGlue] --> C[C++] --> A[ARM64 app]
  ISO --> A
  A --> M[XeniOS Metal renderer]
```

| Component | Role |
| --- | --- |
| CPU | ReXGlue 0.13.1 translates PowerPC functions ahead of time |
| GPU | The Metal driver translates Xbox 360 shaders and records pipelines |
| System | The patched runtime handles guest memory, files and input. RemoteIO plays sound on iOS |

## What you need

Use an Apple Silicon Mac with Xcode, the iPhoneOS SDK, CMake 3.25 or later, Ninja, Python 3, the ReXGlue 0.13.1 ARM64 SDK, MoltenVK and a Release Ninja build of XeniOS. The Metal driver requires iOS 26 or later. Use your own development signing identity and provisioning profile.

### Verified disc revision

| Title ID | Media ID | Version | Disc |
| --- | --- | --- | --- |
| 45410852 | 46B1AEB5 | 0.0.0.2 | 1 of 1 |

[disc-manifest.json](disc-manifest.json) pins the executable hash.

## Build

Run from the project root. Use a private working directory under `local/`.

### 1. Translate the game code

```sh
rexglue_sdk='/path/to/extracted/rexglue-sdk'
iso='/path/to/The Lord of the Rings - Conquest.iso'
python3 stage.py "$iso"
(cd local && "$rexglue_sdk/bin/rexglue" codegen lotrconquest_manifest.toml)
```

`stage.py` verifies the disc and extracts `default.xex`. Codegen translates about 36,000 functions.

### 2. Build the iOS runtime

The released ReXGlue 0.13.1 libraries target macOS, so the runtime is built from source with the [runtime patches](runtime-patches) applied. Set `moltenvk_ios` to the full path of `static/MoltenVK.xcframework/ios-arm64/libMoltenVK.a` in the MoltenVK package.

```sh
git clone --branch v0.13.1 --recurse-submodules \
  https://github.com/rexglue/rexglue-sdk.git local/rexglue-source
for patch in runtime-patches/*.patch; do
  git -C local/rexglue-source apply "$PWD/$patch" || exit 1
done
moltenvk_ios='/path/to/ios-arm64/libMoltenVK.a'
ios_sdk=$(xcrun --sdk iphoneos --show-sdk-path)
cmake -S local/rexglue-source -B local/rexglue-source/out/build/ios-arm64 -G Ninja \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0 \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_MACOSX_BUNDLE=OFF \
  -DCMAKE_BUILD_TYPE=Release -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF \
  -DIconv_IS_BUILT_IN=OFF -DIconv_LIBRARY="$ios_sdk/usr/lib/libiconv.tbd" \
  -DREXGLUE_IOS_MOLTENVK_LIBRARY="$moltenvk_ios"
cmake --build local/rexglue-source/out/build/ios-arm64 --parallel 8 --target \
  rexapp rexxam rexxbdm rexfilesystem rexapu rexhid rexui rexgpu-xenos-vulkan \
  rexapu-sdl3 rexhid-sdl3 rexui-sdl3
```

The app expects the finished `.dylib` files in `local/rexglue-source/out/ios-arm64`.

### 3. Build the Metal driver

Build XeniOS for iOS first. The driver applies the [renderer patches](metal-driver/patches) to local copies of the affected source files. When Xcode has replaced the SDK version the XeniOS build was configured with, the scripts use the installed SDK.

```sh
XENIOS_SOURCE='/path/to/XeniOS' \
XENIOS_BUILD='/path/to/XeniOS/ios-release-build' \
REXGLUE_SDK="$rexglue_sdk" \
  metal-driver/build-ios.sh
```

The result is `local/xenios-gpu/ios/librexgpu-xenos-metal.dylib`.

### 4. Build the app

```sh
cmake -S ios-app -B local/build-ios -G Ninja \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0 \
  -DCMAKE_BUILD_TYPE=Release -DREXGLUE_RECOMP_OPTIMIZATION=O1 \
  -DREXGLUE_SDK="$rexglue_sdk" -DREXGLUE_IOS_SOURCE="$PWD/local/rexglue-source" \
  -DLOTRCONQUEST_METAL_DRIVER="$PWD/local/xenios-gpu/ios/librexgpu-xenos-metal.dylib"
cmake --build local/build-ios --parallel 8
```

Place your own recorded `45410852.xsh` and `45410852.metal.xpso` in `local/shader-store/` before configuring to bundle them. Without recordings the app builds each pipeline on first use. See [Shader compilation](#shader-compilation).

### Windowed macOS build for testing

Build XeniOS for macOS with Ninja and LTO disabled. Set `XENIOS_SOURCE` and `XENIOS_BUILD` to the source and Mac build directories, respectively.

```sh
REXGLUE_SDK="$rexglue_sdk" sh metal-driver/build-mac.sh
cmake -S local -B local/build-mac -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DREXGLUE_RECOMP_OPTIMIZATION=O1 \
  -Drexglue_DIR="$rexglue_sdk/lib/cmake/rexglue"
cmake --build local/build-mac --parallel 8
cp local/xenios-gpu/librexgpu-xenos-metal.dylib local/build-mac/
local/build-mac/lotrconquest --app.root="$PWD/local/mac-run" --title.game_root="$iso" \
  --gpu.driver=metal --apu.mute=true --ui.fullscreen=false --hid.shared_pads=true --kernel.headless=true
```

`LOTRCONQUEST_INPUT=<file>` attaches a scripted gamepad that plays the commands written to that file ([input_script.cpp](mac-app/input_script.cpp)). The Mac build also accepts test commands there, such as `cmd unlock` ([test_commands.cpp](mac-app/test_commands.cpp)).

## Install and run

Sign the libraries in `local/build-ios/lotrconquest.app/Frameworks` first. Embed a development profile for `org.lotrconquestrecomp.ios` and sign the app with matching entitlements. Install the signed app on the provisioned device. Use Finder file sharing to put the disc in the app's Documents folder as `The Lord of the Rings - Conquest.iso`. Preserve the spaces.

## Controls, HUD and settings

Use a gamepad or the touch controls. Press Start at the title. The game creates its save by itself and saves at certain points without asking.

| Control | Action |
| --- | --- |
| Left stick, right stick | Move, camera (press to centre it) |
| X, Y, B | Light, medium and heavy attack |
| A | Jump |
| LT, RT | Block, throw |
| LB with an attack | Special ability |
| RB | Interact |
| Back, Start | Map and objectives, pause menu |

The overlay includes a movable control layout, Fit and Fill modes, frame rate, memory and thermal status.

In Settings, **Background shader compilation** takes effect after fully closing and reopening the game. It defaults to off. Turning it on can reduce pauses when new effects appear, but some draws still have to wait and effects can briefly look wrong. Both modes prebuild recorded pipelines at launch.

## Performance

### iPhone Duo

First launch, one session of 2 minutes 17 seconds, thermal state 1.

| | Result |
| --- | --- |
| Frame rate | 7 of 9 windows of 300 frames at 30.0 FPS, the other two at 29.8 and 29.6 |
| Longest frame | 148 ms |
| Frames over 50 ms | 3 of 2,700 |
| GPU busy | 10 to 61% |
| Memory | 1.1 GB, with 2.3 GB left |
| Preparing shaders | 34.8 s for 5,124 pipelines |

### Mac

Measured on a Mac, muted, in 43 launches, one mission or map at a time. Two of them stayed in the menus because the script lost a button press. Four copies ran at once, next to other games and compilers, so the Mac was overloaded for most of that time.

| | Result |
| --- | --- |
| Windows of 300 frames without a frame over 50 ms | 76, all at 29.9 to 30.1 FPS |
| All 644 windows, with loading, first-use shader builds and the other work | mean 25.9 FPS |
| GPU busy | up to 15% |
| Memory | up to 2.4 GB |

## Technical notes

The [manifest](lotrconquest_manifest.toml) names the `setjmp` and `longjmp` functions, translates `vexptefp` exactly and gives four jump tables their true length. The analysis had read them past their ends, into the next table, and one of the functions did not compile for that reason. [game_fixes.cpp](game_fixes.cpp) holds the hooks into the game's code.

### Asking whether something is hidden

The renderer asks the GPU which objects are hidden behind others and reads the answers on the main thread while it draws the next picture. The function that reads one answer (`sub_82517FD0`) asked up to 65,536 times in a row until it was there, so in a level the main thread held a whole core most of the time. The hook asks in the same way and rests between two tries: it yields for the first 0.2 ms, then sleeps 50 µs at a time. The main thread went from 98% of a core to 12 to 17% on the Mac, at the same 30 FPS. About 1 in 100 answers is not there at once. An answer that takes longer than 100 ms is left out and the object counts as visible, so it is drawn. This was seen only while the Mac was overloaded with other work.

### The hard disk cache

On a console with a hard disk the game copies each level's files to the disk's cache partition while it plays. The runtime reported that the partition was mounted although there is none. The copier then opened the first file, failed to create its copy and tried again about 700 times a second, in every level. `XMountUtilityDrive` (`sub_8222AD38`) now answers what a console without a hard disk does, and the copier (`sub_8273B698`) rests when there is no cache.

### Waiting for the GPU

The Direct3D library in the game checks whether the GPU has caught up (`sub_8212FC50`) and calls the check again at once while the answer is "not yet". Its pauses translate to nothing. The hook yields to other threads for the first millisecond of a wait and then sleeps 0.1 ms between checks.

### Shader compilation

The app merges bundled recordings into its cache and displays **Preparing shaders** while Metal builds stored pipelines. A previously unseen shader can pause the game on first use. The private store used here has 622 shaders and 5,124 pipelines from the recorded missions and maps. On macOS the store is under `~/Library/Caches/rexgpu-xenos-metal/shaders/shareable/`. Use [the merge tool](tools/merge_shader_store.py) with only this title's recordings. Keep the files private because they contain game code.

### Opening every mission

Instant Action offers every map from the start, but the missions of both campaigns open one after another. The executable holds a cheat that opens them all (`sub_82570A00`). The test command `cmd unlock` in the Mac build sets the same values in the player's progress. This is how every mission was checked and its shaders recorded. The phone build does not contain this command.

### Occlusion queries

The app uses the renderer's `fast` mode, which the phone session ran with. On the Mac, half of the missions and maps were played in that mode and the other half in `strict`. The pictures taken in both showed complete scenes.

### Leaving the app

iOS refuses GPU work from an app in the background. The app therefore finishes the submitted work and holds the GPU command thread when it leaves the foreground, and goes on when it returns. On the Mac the game went on at 30 FPS after pauses of 0.1 to 70 seconds in the menus. On the phone the GPU was idle 0 ms after the app went to the background.

### Runtime patches

| Patch | Purpose |
| --- | --- |
| [0001](runtime-patches/0001-darwin-vm-region.patch) | Memory region queries on Darwin |
| [0002](runtime-patches/0002-ios-runtime-build.patch) | Build the runtime libraries for iPhoneOS |
| [0003](runtime-patches/0003-ios-metal-presentation.patch) | Present through the UIKit window's Metal layer |
| [0004](runtime-patches/0004-ios-guest-memory.patch) | Guest memory backing on iOS |
| [0005](runtime-patches/0005-stream-large-disc-images.patch) | Read large disc images in chunks when a whole-file mapping fails |
| [0006](runtime-patches/0006-ios-gpu-timing.patch) | GPU timing for the HUD |
| [0007](runtime-patches/0007-sdl-display-pixel-density.patch) | Selectable output pixel density |
| [0008](runtime-patches/0008-integer-resolve-destinations.patch) | Correct integer-format render-target copies |
| [0009](runtime-patches/0009-readback-size-limit.patch) | `gpu.xenos.readback_resolve_max_kb` |
| [0010](runtime-patches/0010-idle-yield-sleep.patch) | Idle workers sleep instead of spinning |
| [0011](runtime-patches/0011-guest-memory-uploads-at-submission-start.patch) | `gpu.vulkan.upload_guest_memory_at_submission_start` |
| [0012](runtime-patches/0012-pause-gpu-while-inactive.patch) | Stop GPU work while the app is not active |
| [0013](runtime-patches/0013-resolve-to-texture.patch) | `gpu.xenos.resolve_to_texture` |
| [0014](runtime-patches/0014-no-placeholder-pipelines.patch) | No render-thread stalls for shader compilation |
| [0015](runtime-patches/0015-reset-gpu-ring-on-initialization.patch) | Reset both GPU ring positions when a ring is initialized again |
| [0016](runtime-patches/0016-memexport-readback-changed-words.patch) | Copy back only the words a shader export changed |
| [0017](runtime-patches/0017-stream-large-packages.patch) | Read large STFS packages in chunks when a whole-file mapping fails |

Patches 0008, 0009 and 0011–0016 apply to the Vulkan fallback. On Metal, the app calls `RexMetalSetPaused` when it loses foreground access.

## Repository layout

| Path | Contents |
| --- | --- |
| `ios-app/`, `ios-cpu/` | UIKit host, controls, audio and CPU build |
| `mac-app/` | Windowed test host and scripted SDL gamepad |
| `metal-driver/` | Renderer adapter, patches and build scripts |
| `tools/`, `templates/` | Disc verification, shader merging and registration template |
| `local/` | Ignored private build files |

## License

The runtime patches and registration template retain the [ReXGlue license](third-party/ReXGlue-LICENSE). The driver headers mirror XeniOS and Xenia interfaces and retain their [license notice](third-party/XeniOS-LICENSE). The game and its assets belong to their respective owners.
