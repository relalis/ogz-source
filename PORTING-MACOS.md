# Open GunZ: Vulkan / MoltenVK / macOS port

This tree ports the Gunz client from Direct3D 9, DirectInput, FMOD, DirectSound and GDI to
**Vulkan (MoltenVK on macOS), SDL2, miniaudio and FreeType**. Engine logic was left as it was; the
changes sit below it (renderer, window/input, audio, fonts) plus the shims needed so the
Win32-flavoured engine code compiles on UNIX.

The MatchServer, Locator and PatchCreator are unchanged in behaviour and still build on Linux
(see "Server").

## Status at a glance

| Area | State |
|---|---|
| Client compiles and links with clang on **Linux** (CMake, `-DGUNZ_BUILD_CLIENT=ON`) | done, verified |
| Vulkan device layer passes its own smoke test on Linux (lavapipe, validation layers, 0 errors) | done, verified |
| Client starts, creates a window, logs, loads config, exits cleanly when game data is missing (Linux, Xvfb) | verified |
| MatchServer / PatchCreator Linux build | verified after the port |
| **Client on macOS / MoltenVK** | **never built or run**; see "Untested" |
| **Client with real game data (menus, in-game rendering, sound, input)** | **never run**; no game data was available |

## Building on macOS

```sh
brew install cmake ninja pkg-config sdl2 freetype bullet opus portaudio libsodium \
             curl openssl@3 sqlite zlib molten-vk vulkan-loader vulkan-headers
./build-macos.sh                       # -> build/macos/bin/Gunz
./run-macos.sh /path/to/client/data    # directory containing system/, Model/, Maps/, Sound/ ...
```

The game treats its data directory as its working directory. The original used the directory of
the executable; `run-macos.sh` sets `GUNZ_DATA_DIR` to override that, so the binary need not sit
in the data folder. User data (config, logs, replays, screenshots) goes to `~/Documents/Open GunZ`;
the file-backed replacement for the Windows registry lives in
`~/Library/Application Support/<app>/registry.ini`.

The client needs an assets/data set from the original game; none is included.

### Linux client

```sh
./build-linux.sh              # client -> build/linux-client/bin/Gunz
./run-linux.sh /path/to/data  # needs a Vulkan driver (mesa-vulkan-drivers, NVIDIA/AMD)
```
Needs the same libraries as above (`libsdl2-dev libfreetype-dev libbullet-dev libopus-dev
portaudio19-dev libsodium-dev libcurl4-openssl-dev libssl-dev libsqlite3-dev libvulkan-dev`).

## Server

The dedicated server build is the original one. On a Linux server:

```sh
./build-linux.sh server   # MatchServer, Locator, PatchCreator -> build/linux-server/bin/   (./build-linux.sh all builds both)
```

`GUNZ_BUILD_CLIENT` defaults to ON only on macOS. The client and the server cannot be built in
one CMake tree, because the `RealSpace2` target has different source lists for the two. When
`GUNZ_BUILD_CLIENT=ON` the server targets are skipped by default (`GUNZ_BUILD_SERVER=OFF`).
Server targets stay C++14, the client builds as C++17.

## What was changed

### Renderer: `src/RealSpace2/Gfx` ("RGfx")
An in-repo device layer that keeps the D3D9-style fixed-function API the engine already calls
(`RGDevice`, `RGTexture`, `RGSurface`, render/texture-stage state, `DrawIndexedPrimitive`, ...) and
implements it on Vulkan 1.0 (+ portability enumeration and `VK_KHR_portability_subset` for
MoltenVK). Fixed-function state is emulated by one uber vertex shader and one uber fragment shader
(`Shaders/ff.vert`, `ff.frag`; prebuilt SPIR-V is checked in as `*.inc`, regenerate with
`tools/port/gen_spirv_inc.py`). Pipelines are cached by state. Memory is via VMA (`src/sdk/vma`).
All D3D9/D3DX types and constants were renamed to `RG*` (`tools/port/rename_d3d.py`,
`tools/port/gen_constants.py`). The old experimental Vulkan code and its headers were removed.

### Window, events, input: `src/platform`
* SDL2 window (`SDL_WINDOW_VULKAN`). SDL events are translated into synthetic `WM_*` messages
  and delivered to the game's own `WndProc`, so the existing Mint2/Gunz input paths are unchanged.
* `win32_compat.h` is force-included (`-include`) into client targets only. It provides the Win32
  types, constants, string/time shims and a few functions the engine expects.
  `win32_system.cpp`, `MRegistryPosix.cpp` and `CmlPosix.cpp` supply the rest (message boxes,
  `ShellExecute` via `open`/`xdg-open`, registry as a key/value file, code-page conversion as
  UTF-8, documents path, recursive file search).
* `ZDirectInput` was rewritten on SDL with the same public interface. Key bindings are still DIK
  scancodes (`dik_codes.h`, generated from the old DirectInput header), so existing configs keep
  working. Mouse, wheel, keyboard and joystick (with rumble in place of force feedback) are supported.

### Audio
`ZSoundFMod` was replaced by `ZSoundDevice` (miniaudio). Samples are decoded to PCM (Ogg via
stb_vorbis); 64 channels, 3D positioning with the game's coordinate system converted to
miniaudio's, volume/pan/mute, loops, and music with end-of-track callback. `RealSound`
(DirectSound) was deleted.

### Fonts
`RFont` now uses FreeType instead of GDI/GDI+. Glyphs are cached by code point; outline and
shadow styles are reproduced. Font search order: `$GUNZ_FONT_DIR`, `Font/`, `font/`, `.`, then
system font folders on macOS/Linux, with fallback faces for CJK.

### Other source changes
* UPnP (Windows COM) became a stub; the original is kept as `Gunz/upnp_win32.cpp`.
* Crash dump handling, IE window hiding, window enumeration: no-ops.
* The old `WinMain.cpp` is a plain `main()`.
* Screenshots read back the render target (there is no front buffer on Vulkan).
* Two real undefined-behaviour spots surfaced under clang `-O2` and were fixed without changing
  behaviour: pointer arithmetic before a buffer in `ZApplication::ParseArguments`, and a
  missing explicit instantiation in `ZReplay.cpp`.
* `cml/optional.h` uses `std::optional` when compiled as C++17.

## Known limitations

* **Programmable shaders are not supported.** The device reports vertex/pixel shader version 0, so
  the engine takes its fixed-function path.
* **Occlusion queries are stubbed** and always report "visible" (only affects culling efficiency).
* No HiDPI handling: the window is created in points and the swapchain follows its size.
* IME / text composition (Korean, Japanese, Chinese input) is unsupported; plain text entry works.
* Global hotkeys, clipboard and window-flash APIs are no-ops.
* Narrow strings are treated as UTF-8 (with a Latin-1 fallback). Data files that rely on legacy
  code pages (e.g. CP949) will display wrongly until converted.
* Clan emblem HTTP download is stubbed.
* UPnP port mapping is unavailable.
* The Windows build of the client was removed; `launcher` and `PartsIndexer` are Windows-only
  tools that still use Direct3D 9 / `sdk/dx9` and are not part of this port.
* Offline lightmap generation (`LightmapGenerator`) is compiled but has not been run.

## Untested (please check these first on a Mac)

1. The build itself: Apple clang, Homebrew library discovery, linking SDL2/Vulkan/Bullet/Opus/PortAudio.
   Expect to fix small things (missing includes, `-Wl` flags, library paths).
2. MoltenVK: device creation, swapchain/`VK_KHR_portability_subset` handling, any feature the uber
   shader needs that MoltenVK lacks. The layer was validated only on lavapipe.
3. Everything that needs game data: map loading, models, UI skins, in-game rendering correctness,
   alpha blending/fog/lighting parity with D3D9, shadows, effects.
4. Audio devices on macOS (miniaudio/CoreAudio), 3D sound balance, music looping.
5. Input: mouse capture/relative mode, key mapping on non-US keyboards, gamepads.
6. Font rendering and metrics against the original GDI layout.
7. Networking against a real MatchServer (the networking code is unchanged, but was only compiled).

Run with `RGFX_VALIDATION=1` and the Vulkan validation layer installed to get validation output
from the device layer.

## Findings from running on a real Mac (reported by users, fixed blind from logs)

- arm64: `RMath.h` has a scalar 4x4 inverse when SSE is unavailable.
- `MSignalEvent` on Apple is a non-blocking pipe (no eventfd).
- MoltenVK needs `primitiveRestartEnable` for strip topologies.
- RHW (pre-transformed) vertices are absolute render-target pixels; `SetViewport` only clips them (Mint clip rects).
- `MSocket::Error` is Windows-numbered; POSIX `GetLastError()` now translates errno into it. Before this fix a
  non-blocking `connect()` (EINPROGRESS = 36 on macOS) was treated as a failure and the client never contacted the
  MatchServer. Connect results are now taken from `SO_ERROR`.
- Release builds only list servers from a Locator (`system/locale.xml`/`system.xml` `LOCATORLIST`, UDP port 8900).
  `./run-macos.sh <datadir> --direct` adds the "Debug Server" entry that connects to a typed IP/port.

macOS status is still unproven by the author: everything above was checked on Linux (lavapipe, loopback sockets) only.

- Server (`NetIO` asio backend): the I/O thread used to start before the first accept was queued, so `io_context::run()`
  could return immediately and leave the context stopped; the listening socket then completed TCP handshakes in the
  kernel but the MatchServer never accepted or replied (symptom: client connects, no data comes back). It now uses a
  work guard, queues the accept first, and joins the thread on shutdown. Rebuild the MatchServer after pulling this.
- `MCriticalSection` (POSIX) is a recursive mutex, like a Win32 CRITICAL_SECTION. With a plain `std::mutex` the client
  deadlocked right after "Server Connected" (recv lock taken twice while posting the login).
- Win32 auto-reset events: the TCP client socket thread must consume its send event (`ResetEvent`) or the signalled
  send pipe wins every `select()` over the kill event and `MClientSocket::Disconnect()` joins forever (client froze
  after login/disconnect).
- `MZip.cpp` had `typedef unsigned long dword;` inside the packed on-disk zip header structs. `unsigned long` is 64-bit on
  macOS/Linux, so no `.mrs` archive could be read (maps, and anything else inside archives, were missing: "Can't create
  a Game!"). It is `uint32_t` now.
- Fullscreen/borderless use SDL's "fullscreen desktop" without a macOS Space transition (covers menu bar/Dock) and render
  at the desktop size (the swapchain follows the window); the configured resolution only applies in windowed mode.

## In-game input (movement dead, whole SMG clip per click, no vertical look)
- `ZTimer::TicksPerSecond` was only initialised under `#ifdef WIN32`, so on POSIX it stayed 0 and every frame's elapsed time
  was ticks/0 = +Inf. Movement integrates elapsed time (no motion) and the weapon delay counter passed instantly (whole clip per click).
  Now defaults to 1000 (timeGetTime is ms).
- Mouse look: SDL relative mouse mode is now enabled while in a match with the cursor hidden
  (`ZGameInterface::UpdateRelativeMouse`), disabled on focus loss, and `SetCursorPos` recentring is ignored in that mode.

## Exit hang, map textures, Linux client
- Exit hang: the client socket thread waits on {socket, send, kill} and select-style waits return the *lowest* signalled
  index. During a match the socket is always readable, so the kill event was never reached and `Disconnect()`/`~MClient`
  joined forever. `MTCPSocketThread` now has an atomic `m_bKillRequested` checked at the top of every loop.
- Map textures: `GetRefineFilename` (and `GetFullPath`/`GetRelativePath`) used `realpath()`/`dirname()` on names that only
  exist inside .mrs archives, producing garbage like "<datadir>\xxx". POSIX versions now normalise purely as strings
  (`PosixFullPath`), which also removes a `realpath` buffer overflow that aborts under `_FORTIFY_SOURCE` on Linux.
  A material whose texture cannot be loaded is now logged ("map texture '...' could not be loaded").
- Linux client: `./build-linux.sh [client|server|all]` and `./run-linux.sh <datadir>`. The client no longer links libstdc++
  statically (it dlopens Vulkan drivers); the server still does.

## Shutdown hangs (round 2)
- `TaskManager` (mesh loader worker) was a detached thread blocked on a condition variable; destroying the static at exit()
  hung (reproduced on Linux with gdb). It is now joined, with a Quit flag.
- `MThread::~MThread` calls `Destroy()` but cannot reach the derived kill events (non-virtual, derived part already gone), so
  any still-running socket thread hung the process. `MClientSocketThread` and `MSocketThread` now stop themselves in their own
  destructors.
- `MSocketThread` (UDP/locator): atomic kill flag checked every iteration (select returns the lowest signalled index), event is
  reset *before* flushing (a request queued between flush and reset lost its wake-up), the datagram socket is considered
  writable from the start, and its descriptor is no longer closed twice (once by the wrapping MSignalEvent, once by CloseSocket).
- Watchdog: `OnDestroy` starts a 10 s timer on POSIX that logs "Shutdown did not finish within 10 seconds; forcing exit" and
  `_exit(0)`s, so a future hang can never require a force-kill and the log shows it happened.

## Socket address layout (Locator list empty on macOS)
`MSocket::sockaddr_in` is the Windows layout (16-bit family). macOS/BSD use `{uint8 len; uint8 family; ...}`; passing the
Windows layout straight to `sendto`/`bind`/`connect` hands the kernel family = AF_UNSPEC, and the results of `recvfrom`/
`accept`/`getsockname` came back in the BSD layout. All POSIX wrappers in `MSocket.cpp` now translate in both directions
(`sockaddr_xlat`). `MSafeUDP` also logs the first six UDP sends/receives unconditionally ("UDP: sendto N bytes -> ip:port
returned R", "UDP: received N bytes") so an empty server list can be diagnosed from the log alone. A Wine capture of the
Windows build shows the expected exchange: client -> locator 11 bytes, locator -> client 38 bytes.

## macOS: signal events could never be signalled (root cause of the empty Locator list)
`MSignalEvent`'s pipe-based constructor initialised `EventHandle` from `MakeSignalPipe(WriteHandle)` in the member-init
list. `WriteHandle` is declared *after* `EventHandle` and has a default member initialiser (`= -1`), so that initialiser ran
afterwards and wiped the pipe's write end. `SetEvent()` then wrote to descriptor -1, silently, and every wait on a
send/ack/kill event on macOS only ever woke by timeout. The UDP thread therefore never flushed the queued Locator request.
The constructor now assigns in its body. Moves also no longer leave the source holding (and double-closing) the same
descriptors. Also: an empty destination host ("" - the legacy agent peer) now fails quietly in `MNetLink::MakeSockAddr`
instead of logging on every frame.

## Release cleanup
All temporary diagnostics were removed once the Locator list, login, matches and shutdown were confirmed working on macOS:
`GUNZ_NET_DEBUG`, `GUNZ_UI_DEBUG`, `GUNZ_TEST_MAP` and the always-on `UDP:` / `UDP thread:` / `Locator:` log lines. What stays:
- `GUNZ_DATA_DIR` (set by `run-macos.sh` / `run-linux.sh`), `GUNZ_FONT_DIR`.
- `--direct` / `GUNZ_DIRECT_CONNECT=1`: show the "Debug Server" entry (connect to a typed IP/port without a Locator).
- Shutdown watchdog: if exiting takes longer than 10 s the process logs one line and terminates instead of hanging.
- Failure logging that existed before (socket errors, missing map textures).
