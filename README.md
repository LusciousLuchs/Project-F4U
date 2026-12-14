# Flight Deck

A WW2 Pacific carrier flight sim built on **Godot 4.8**. The whole game is a **C++ GDExtension** and the project
has **no GDScript**: `project.godot` and `main.tscn` are plain data, and `main.tscn` holds a single `FlightDeck`
node implemented in C++. The models are built by a **Blender** script.

The focus is carrier flying: taking off from a pitching deck, flying the pattern, and getting back aboard on the
LSO's paddles or by lining up the IJN deck lights. You can fly four aircraft, each from its own navy's carrier:

| Navy | Aircraft | Role |
|------|----------|------|
| USN | Vought F4U-1D Corsair | carrier fighter |
| USN | Douglas SBD-5 Dauntless | dive bomber |
| IJN | Mitsubishi A6M5 Zero | carrier fighter |
| IJN | Nakajima B5N2 Type 97 ("Kate") | torpedo bomber |

Both task groups are at sea in every mission. Each has a carrier, heavy and light cruisers and a destroyer screen,
and now and then a battleship. Island missions add two islands with airfields, a ground war, surface forces and PT
boats. The ships and vehicles that you do not fly follow historical classes. Their names are fictional.

| | United States | Japan |
|---|---|---|
| Carrier | *Essex* class (CV) | *Shōkaku* class |
| Battleship (rare) | *Iowa* class | *Yamato* class |
| Heavy cruiser | *Baltimore* class | *Takao* class |
| Light cruiser | *Cleveland* class | *Agano* class |
| Destroyer | *Fletcher* class | *Kagerō* class |
| Motor torpedo boat | Elco 80-ft PT | T-14 gyoraitei |
| Infantry | US Marines (M1 Garand, BAR) | Imperial Japanese Army (Type 99, Type 96 LMG) |
| Trucks | GMC CCKW-353 2½-ton 6x6 | Isuzu Type 94 6x4 |
| Tanks | M4A2 Sherman (USMC) | Type 95 Ha-Go |
| AA | 40 mm Bofors, M45 quad .50, 90 mm M1 | 25 mm Type 96 triple, 12.7 cm Type 89 twin |
| Aircraft ashore | Corsairs and Dauntlesses in revetments | Zeros and Kates in revetments, scrambled to defend |

Each class carries its own speed, turning circle, armour, main and secondary batteries, AA fit and, where it had
them, torpedoes: the Type 93 on the Japanese cruisers and destroyers, the Mk 15 on the Fletchers and the Mk 13 on
the PT boats. The Yamato fires Type 3 incendiary shells at aircraft formations.

## Rendering: Vulkan and Direct3D 12 (no DX11)

The project uses the Forward+ renderer with **Vulkan** by default and **Direct3D 12** on Windows
(`rendering_device/driver.windows="d3d12"`, each falling back to the other). To choose one when launching:

```
godot --path project --rendering-driver vulkan
godot --path project --rendering-driver d3d12
```

Under **Wine/Proton** the extension switches the default to Vulkan before the renderer starts (it checks
ntdll for `wine_get_version`). VKD3D's translation of Godot's D3D12 path is the less reliable one under Proton,
and Godot does not fall back once a D3D12 device has been created. A `--rendering-driver` argument on the
command line always wins.

Godot 4 has **no Direct3D 11 backend**. On hardware without Vulkan or D3D12, the closest fallback is Godot's
OpenGL 3 "Compatibility" renderer (`--rendering-method gl_compatibility`). The game does not depend on any
Forward+-only feature, but it is tuned for Forward+.

## Layout

```
Project-F4U/
  CMakeLists.txt            builds godot-cpp, the simulation library, the extension, tests and tools
  src/sim/                  the simulation: plain C++20 with no Godot dependency (namespace pac)
    Aircraft.*  AircraftData.cpp   6-DOF flight model, engine and systems, component damage model, the 4 types
    World.*                        ships, AA, bullets, bombs, torpedoes, arresting gear, LSO, debris, radio
    AI.*                           AI pilots (and the player's autopilot): CAP, dive and torpedo attacks, deck ops
    Ships.cpp                      the ship classes: layouts, turrets, gunnery, torpedoes, ship handling and orders
    Ground.*                       islands (heightfields, reefs, jungle, airfields), troops, vehicles, guns, buildings
    Terrain.cpp  Noise.hpp         shaped islands: coastlines, harbours, reefs, ridges and cones on coarse grids with
                                   fine windows over the airfields and beaches
    Maps.*                         the eight maps: islands, fields, garrisons, carrier stations, wind, fleets at anchor
    Mission.*                      carrier missions, island strikes (airfield, close support, shipping), free flight,
                                   and custom scenarios with their goals
    Scenario.*                     the scenario format (text, one thing per line), the built-in examples
  src/game/                 the Godot front end (namespace fd), all C++
    FlightDeck.*            root node: input (keyboard, mouse, gamepad), menu, missions, debrief, command line
    Scene.*                 sky, sun, ocean, clouds, models, animation, debris, particles, wakes, LSO, wires
    Land.cpp                island terrain, jungle canopy, trees, revetments, ground units, infantry
    Camera.*                cockpit, chase, orbit, padlock, tower/LSO, fly-by, other-aircraft views
    Hud.*                   instrument panel, gunsight, LSO / deck lights, damage panel, labels, menu, debrief
    Audio.*                 the shared synth into an AudioStreamGenerator
  src/shared/               front-end code with no engine types: game state, menu state, the camera rig, the
                            sound, and UpdateKit.* (the updaters' version compare, release-feed reader, SHA256SUMS
                            and SHA-256)
    Editor.*                the scenario editor: chart, palette, properties panel, files; it draws into a list of
                            shapes, text and images that each front end plays back
    Menu.cpp                the menu's steps (side, aircraft, map, mission; custom scenarios; the editor)
    ReefSheet.*             the pale water over reefs and shallows, with edges smoothed off the terrain grid
    Synth.*                 the sound scene: engines, rounds, bursts, hits, cockpit and deck noises placed around
                            the camera (propagation delay, doppler, air absorption), the cockpit and canopy buses
    SynthVoices.*           the voices: a radial engine with its propeller, and one-shot patches (gunshots by
                            calibre, flak, bombs, splashes, hits by part, the wire, gear locks ...)
    Dsp.hpp                 noise, filters, a sine table, smoothing
  src/foundry/              the Foundry front end (in progress): FlightDeck-Foundry.exe
    main.cpp                window, input (keyboard, mouse, XInput gamepad), menu, missions, command line
    Scene.*                 sky dome, sea, the Blender models posed from the sim, clouds, smoke, flak, wakes, tracers
    Hud.cpp  HudKit.*       the Godot HUD's code on Foundry's 2D drawing
    Land.*                  island terrain, jungle canopy, reef water, trees, revetments, ground units, infantry
    Frame.hpp               sim-to-engine frame conversions
    Audio.*                 the shared synth into a Foundry audio stream (WinMM)
    Updater.*               the in-game updater over WinHTTP (same flow as the Godot build's)
  blender/build_models.py   builds every aircraft, ship class, vehicle, soldier, building and tree
                            -> blender/models/*.blend + project/assets/models/*.glb
  tools/fd_dump.cpp         writes blender/specs.json (geometry straight from the simulation's airframe data)
  tools/fd_sound.cpp        sound check: flies scripted scenarios and writes what the synth makes of them to WAV
  tests/sim_tests.cpp       native tests of the flight and damage model, deck ops, AI and missions
  tests/shared_tests.cpp    native tests of the shared front-end code (updater helpers, SHA-256, the synth)
  project/                  the Godot project (no scripts)
  packaging/                Windows release: build_windows.sh, installer.nsi (NSIS, both builds), PLAYING.txt
                            (playing_foundry.py writes the Foundry build's), icon
  thirdparty/godot-cpp      git submodule
  thirdparty/foundry        git submodule: the Foundry engine (Vulkan, Windows), for the port
```

## Building

You need CMake 3.17 or later, a C++20 compiler and Godot 4.8. Fetch the submodule first:
`git submodule update --init thirdparty/godot-cpp`.

**Linux**
```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j            # -> project/bin/libflight_deck.linux.template_debug.x86_64.so
./build/fd_sim_tests              # simulation tests
```

**Windows**: open the repository root in Visual Studio or CLion (CMake project) and build the `flight_deck` target. Or
cross-compile from Linux with mingw-w64:
```
cmake -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-win --target flight_deck -j
```
Both ways produce `project/bin/libflight_deck.windows.template_debug.x86_64.dll`.

For an exported release build, configure with `-DGODOTCPP_TARGET=template_release`.

**Foundry build (in progress)**: the game is being moved to the [Foundry engine](https://github.com/LusciousLuchs/Foundry-Engine).
The Foundry front end shares the simulation, the camera rig and the HUD code with the Godot one. It is Windows only
(Vulkan 1.3), cross-compiled with mingw-w64, and runs on Linux under Proton:
```
git submodule update --init thirdparty/foundry
cmake -B build-fd -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release -DFD_GODOT=OFF
cmake --build build-fd --target FlightDeck-Foundry -j
```
`FlightDeck-Foundry.exe` looks for the models in `assets/models` next to it, then in `project/assets/models`; pass
`--models DIR` to point it elsewhere. It takes the same command line as the Godot build (`--mission recovery
--aircraft f4u --view cockpit`), plus `--size 1600x900`, `--frames N` and `--shot file.ppm --shot-frame N`.
It flies every mission with the menu, HUD, instrument panel, damage panel, effects and gamepad: carriers and ships,
the islands with their jungle, beaches, reefs, airfields and ground units, and an ocean with drifting ripples, a sun
glint and turquoise lagoons, and the same procedural sound as the Godot build. Releases ship it as a preview next to
the Godot build (`FlightDeck-Foundry-<version>-Setup.exe` and `-win64.zip`), with its own installer and updater.

**Sound** is synthesized as the game runs: no recordings. Every engine, round, shell burst, splash and hit in the
sim is a voice placed where it happened, heard late by its distance at the speed of sound, with doppler and air
absorption. To hear the sound without the game, or to tune it:
```
cmake --build build --target fd_sound
./build/fd_sound out/                          # every scenario: launch flyby dogfight dive recovery flak deck
./build/fd_sound out/ dive flyby               # some of them
./build/fd_sound engine f4u 2700 1 1 70 0 4 e.wav   # one engine: type rpm load thrust speed interior seconds
./build/fd_sound patch gun 12.7 g.wav 12.5 20       # one patch: a .50 firing 20 rounds at 12.5 a second
```
Each scenario prints its level second by second and how much of real time the synth took.

**Models**: the `.glb` files are committed. To rebuild them after changing the airframe data:
```
cmake --build build --target fd_dump && ./build/fd_dump blender/specs.json
blender -b --factory-startup -P blender/build_models.py              # all models
blender -b --factory-startup -P blender/build_models.py -- f4u cv_usn   # some of them
```
The script names every moving part and every part that can be shot away. The game finds them by name:
`Prop`, `PropDisc`, `AileronL/R`, `ElevatorL/R`, `Rudder`, `FlapIn/OutL/R`, `DiveBrakeIn/OutL/R`, `GearL/R`, `Hook`,
`Store`, `WingInL/R`, `WingOutL/R`, `FuselageAft`, `StabL/R`, `Fin`, and on ships `Wire0..n`, `Barrier` and the IJN
`LightRed`/`LightGreen` lamps. Hinged parts rotate about their local X axis.

## Release: Windows only, and Linux through Proton

Only a Windows build is shipped. Linux and Steam Deck players run it through Proton or Wine, most easily with
`install-linux.sh` from the release (see `packaging/PLAYING.txt`, which is installed with the game). To build the
release on Linux:

```
GODOT=/path/to/Godot_v4.8-stable_linux.x86_64 packaging/build_windows.sh
```

You need mingw-w64 (posix threads), NSIS 3 (`makensis`), zip, python3 and the Godot 4.8 Windows export templates
(and the `thirdparty/foundry` submodule). The script builds the release DLL, exports `project/export_presets.cfg` ("Windows Desktop", with the pck embedded in the exe)
and writes:

- `dist/FlightDeck-<version>-Setup.exe`: a 64-bit NSIS installer. It installs for the current user (to
  `%LOCALAPPDATA%\Programs\Flight Deck`, no administrator prompt), adds Start menu and optional desktop shortcuts,
  and registers an uninstaller. `/S` installs silently; `/S /UPDATE /PID=<pid> /DIR=<folder>` is how the game updates itself.
- `dist/FlightDeck-<version>-win64.zip`: the same files as a portable zip.
- `dist/install-linux.sh`: the Linux installer and launcher (`packaging/install-linux.sh`).
- `dist/FlightDeck-Foundry-<version>-Setup.exe` and `-win64.zip`: the Foundry build (`FlightDeck-Foundry.exe` and
  `assets/models`), from the same `installer.nsi` built with `-DFOUNDRY`. It installs as its own program, "Flight
  Deck Foundry" (`%LOCALAPPDATA%\Programs\Flight Deck Foundry`), next to the Godot build.
- `dist/SHA256SUMS`: checksums of all of them, which the updaters check before installing anything.

`SKIP_GODOT=1` builds only the Foundry packages (no Godot needed), `SKIP_FOUNDRY=1` only the Godot ones.

To publish a release, bump `config/version` in `project.godot`, commit, and either open the repository's
**Actions** tab, pick **Release** and press **Run workflow** (on `main`), or push a matching tag:

```
git tag v1.0.1 && git push origin v1.0.1
```

`.github/workflows/release.yml` then builds the four files above on GitHub Actions (same script, Godot 4.8 and its
export templates from the Godot releases) and publishes them as the release, with `packaging/release-notes.md` as
its notes. Installed copies find it through GitHub's "latest release" and offer the update.

The version comes from `config/version` in `project.godot`. The icon is rendered from the Corsair model by
`packaging/make_icon.py` (see the comment at the top of that file).

On Linux the one-line install is:

```
curl -fsSL https://github.com/LusciousLuchs/Project-F4U/releases/latest/download/install-linux.sh | bash
```

### Updates

- **Windows (and the zip under Proton):** `src/game/Updater.cpp` asks the GitHub API for the latest release a
  moment after start (exported builds only). If its tag is newer than `config/version`, the menu shows a banner.
  U downloads `SHA256SUMS` and the release's installer, checks the installer's SHA-256, starts it with
  `/S /UPDATE /PID=<pid> /DIR=<game folder>` and quits. The installer waits for the game's process to end, installs over it (keeping
  only the shortcuts the player already has) and starts the new version. If the game's folder is not writable,
  U opens the release page instead. `--no-update-check` (or `FLIGHTDECK_NO_UPDATE_CHECK=1`) turns the check off.
- **The Foundry build:** `src/foundry/Updater.cpp` does the same over WinHTTP on a worker thread, for installed
  copies (those with `assets/models` next to the executable), with `FlightDeck-Foundry-<version>-Setup.exe`. Each
  updater takes only its own installer from the release. `--update-url URL` and `--update-now` work as in the Godot
  build.
- **Linux (`install-linux.sh`):** the launcher checks the latest release before each start (8 s timeout, quiet
  when offline), downloads the portable zip, checks it against `SHA256SUMS`, and swaps the game folder in one
  step. It updates its own copy of the script the same way. It tells the game `--updates-managed-by-launcher`,
  so the in-game banner only says that the update installs at the next start.

Tested under GE-Proton 10 with software Vulkan (lavapipe) on Xvfb, against a local copy of the release URLs serving
a 1.0.1 build: the in-game update of an installed copy and of a portable copy in a folder with spaces and
parentheses (each replaced, relaunched, shortcuts left as the player had them); the installer giving up after 30 s,
changing nothing, while the game is held open; and the Linux script's install, update, refusal of a download that
fails its checksum, offline start, `curl | bash` install, uninstall, and starting the game through Proton. The
Foundry build's update was tested the same way (Wine, a local 1.0.1 release): an installed copy and a portable copy
in `C:\Games (test)\Flight Deck F` were each downloaded, checked, replaced and relaunched.

## Running

```
godot --path project                       # menu
godot --path project -- --mission recovery --aircraft f4u
```

Command-line options go after `--`:

| Option | Meaning |
|--------|---------|
| `--mission launch\|qual\|recovery\|damaged\|sortie\|airfield\|cas\|shipping\|free` | start straight into a mission |
| `--aircraft f4u\|sbd\|a6m\|b5n` | aircraft (default `f4u`) |
| `--map pacific\|leyte\|truk\|midway\|pearl\|makin\|guadalcanal\|iwojima` | map (default `guadalcanal`) |
| `--scenario FILE\|example:N` | fly a saved scenario (or built-in example N) |
| `--editor [--scenario FILE]` | open the scenario editor (on a new scenario for `--map` and `--aircraft`, or on FILE) |
| `--menu-step 0..4` | open the menu at a step (4: the custom scenarios) |
| `--autopilot` | let the autopilot fly; press `T` to take over |
| `--view cockpit\|chase\|orbit\|padlock\|tower\|flyby\|other` | starting view |
| `--warp SECONDS` | fast-forward the mission before the first frame |
| `--damage` | open the damage panel |
| `--seed N`, `--timescale N`, `--other N`, `--help-overlay` | the mission seed, time acceleration, the aircraft followed by `other`, and the controls overlay |
| `--shot PATH --shot-frame N [--quit-after-shot]` | save a PNG of frame N |
| `--camera x,y,z,tx,ty,tz` | a fixed camera at x,y,z looking at tx,ty,tz (simulation metres: x north, y up, z east) |

Headless check, as used during development (software Vulkan under Xvfb):
```
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json xvfb-run -a godot --path project \
  --rendering-driver vulkan --write-movie out/f.png --fixed-fps 30 --quit-after 60 \
  -- --mission recovery --aircraft f4u --autopilot --view tower --warp 44
```

## Controls

The menu has four steps: pick a **side** (United States Navy or Imperial Japanese Navy), then one of that side's
**aircraft**, then a **map**, then a **mission** (a map without an enemy airfield or an invasion leaves those strikes
out). Up/Down (or the D-pad) chooses, Enter (or Right, gamepad A) goes on, Esc (or Left, Backspace, gamepad B) goes
back; on the mission, Enter flies it and `A` (gamepad Y) watches the autopilot fly it. Below the sides are
**Custom scenarios** and the **Scenario editor** (see below). `--aircraft` on the command line picks the side and
aircraft and opens the menu at the missions.

| | |
|---|---|
| Stick | `W`/`S` or Up/Down pitch, `A`/`D` or Left/Right roll, `Q`/`E` rudder, `M` mouse stick (middle button recentres), gamepad left stick + right stick X |
| Engine | `Shift`/`Ctrl` throttle, `1`-`9` and `0` set 10-100 %, `X` water injection (WEP), `C` cowl flaps, `O` fire extinguisher |
| Systems | `G` gear, `F`/`V` flaps down/up, `H` hook, `B` wheel brakes, `Z` dive brakes (SBD), `[` `]` pitch trim, `;` `'` rudder trim |
| Weapons | `Space` or left mouse fire guns, `Enter` drop the bomb or torpedo, `K` charge the guns (clears feed jams) |
| Views | `F1` cockpit, `F2` chase, `F3` orbit, `F4` padlock, `F5` tower / LSO platform, `F6` fly-by, `F7` other aircraft (`N` next); right mouse looks or orbits, wheel zooms |
| Other | `Tab` damage panel, `L` labels, `T` autopilot, `PgUp`/`PgDn` time acceleration, `P` pause, `J` twice to bail out, `F9` help, `F10` hide the HUD, `F12` screenshot, `Esc` menu |
| Gamepad | RT guns, LT brakes, A drop, X gear, B hook, LB/RB flaps, right stick Y throttle, Back changes view, Start pauses |

## Carrier operations

* **Deck launch**: run up on the brakes with half flaps, release, and keep straight with rudder as the tail comes
  up. The deck runs at the ship's speed plus the wind, about 30 knots over the deck.
* **Landing aboard**: gear, flaps and hook down, then fly a flat approach at the type's approach speed: Corsair
  87 kt, Dauntless 75 kt, Zero 68 kt, Kate 63 kt.
  * On the **US** carrier, the LSO on the port quarter signals high, low, fast, slow and come left/right, then
    CUT (chop the throttle) or WAVE OFF. The inset shows his paddles, the radio log gives his grade and the wire
    you caught, and the tower view (`F5`) puts you on his platform.
  * On the **IJN** carrier there is no paddles man. Keep the red lamp level with the green lamp: red above green
    means you are low. Chop the throttle over the round-down yourself.
  * The hook must catch one of the wires. Miss them all and you bolter; go around. A hole in the deck or a
    fouled deck gets you waved off.

## Maps

Eight places, each with its own coastlines, mountains, reefs, harbours and airfields (drawn from a few dozen points per
island, so the shapes are right and the details are invented), its garrisons, where each navy's carriers stand, the
trade wind, and the ships at anchor:

| Map | When | Who holds what |
|-----|------|----------------|
| Pearl Harbor | 7 December 1941 | Oahu (US): Hickam, Ford Island, Wheeler, Ewa, Kaneohe; Battleship Row in the harbour |
| Midway Islands | 4 June 1942 | the atoll (US): the airfield on Eastern Island, the base on Sand Island |
| Guadalcanal | 7 August 1942 | Guadalcanal (Japanese, the Lunga airfield; the Marines land at Red Beach), Savo, Florida and Tulagi |
| Makin Atoll | 20 November 1943 | Butaritari (Japanese seaplane base, no airfield); the Army lands on the lagoon shore |
| Micronesia: Truk Lagoon | 17 February 1944 | Truk (Japanese): Eten, Moen and Param fields; the fleet anchorage in the lagoon |
| Philippine Islands: Leyte Gulf | 20 October 1944 | Leyte and Samar (Japanese): Tacloban and Dulag; the Sixth Army lands |
| Iwo Jima | 19 February 1945 | Iwo Jima (Japanese): Suribachi, the Motoyama airfields; the Marines land on the black-sand beaches |
| Pacific Ocean | | open sea: the carrier groups and nothing else |

Big islands are coarse grids (100-200 m) with fine 25 m windows over the airfields and invasion beaches; the
renderers draw the windows in place of the coarse cells under them.

## Island missions

* **Airfield strike**: hit the enemy airfield, its parked aircraft, fuel and guns, while its fighters scramble.
* **Close air support**: the landing on the map's invasion island (the Marines at Guadalcanal and Iwo Jima, the Army
  at Makin and Leyte), or the Japanese counter-attack on the beachhead if you fly a Japanese type. Break the line of
  bunkers, guns and tanks in front of your troops.
* **Anti-shipping strike**: the enemy's ships at anchor where the map has them (Battleship Row, Truk's anchorage),
  otherwise a cruiser force with PT boats at sea. Hit the biggest ship you can reach.

After an island strike you can land on your own side's island airfield as well as on the carrier. The jungle canopy
is solid: fly into it and you crash. The troops on the ground fight each other on their own. Only what your side's
aircraft destroy counts toward the objective.

## Scenarios and the editor

**Scenario editor** on the menu opens a chart of a map (north up) with a palette on the left and the selected thing's
properties on the right. A scenario is a map, your aircraft and where you start (on your carrier's deck, in the air,
or on the runway nearest a point), the wind, a time limit, the goals that make it a win, and what is in the battle:

* **Carrier task groups** (a carrier with cruisers, destroyers and optionally a battleship), **surface forces**,
  single **ships** of any class at sea or at anchor, **PT boats**;
* **flights** of any type with a job: combat air patrol, strike (the nearest ship to the target X), ground attack,
  escort (the nearest strike of their side) or fighter sweep; how many, the altitude and the pilots' skill;
* **ground units** (troops, tanks, trucks, guns, buildings) and **islands** of your own (size, volcanic or coral,
  airfield, garrison);
* the map's own garrisons and ships at anchor, on or off;
* **goals**: sink ships, shoot down aircraft, destroy ground targets, defend the carrier, survive N minutes, land
  safely. All of them win it; losing your carrier or the time running out ends it.

| | |
|---|---|
| Place | `1`-`8` (or the palette) then click the chart; `Shift`-click keeps placing; `X` swaps the side of new things |
| Select, move | click; drag (a strike's target X drags on its own; `Shift`-drag moves the flight with its target); `Tab` next |
| Change | `Q`/`E` turn; Up/Down pick a row, Left/Right change it (or click the `<` `>`), Enter edits text |
| View | wheel zooms at the pointer, right or middle drag (or drag the empty sea) pans, `F` fits, `+`/`-` |
| File | `Ctrl+S` save, `Ctrl+Z` undo, `Ctrl+D` duplicate, `Delete` remove, `F5` fly it (Esc in flight comes back), `Esc` back to the menu |

**Custom scenarios** on the menu lists the built-in examples and every saved scenario: Enter flies one, `E` edits
it, `N` starts a new one. Scenarios are text files (`*.scenario`) in `%APPDATA%\FlightDeck\scenarios` on Windows and
`~/.local/share/FlightDeck/scenarios` on Linux; one line per thing, `key=value` pairs, so they can be read, fixed and
shared by hand:

```
flightdeck-scenario version=1
scenario name="Example: Hailstone" map=truk player=sbd start=air x=26000 z=34000 alt=4300 hdg=225 wind=70 windkts=10 garrisons=1 anchored=1 time=0
description text="Dawn over Truk. Lead the Dauntlesses through the gap in the reef and put a bomb into the cruisers anchored off Dublon."
goal kind=sink count=1
goal kind=land count=1
item kind=carrier side=usn x=50000 z=60000 hdg=70 kts=22 bb=0 cruisers=1
item kind=flight side=usn x=26200 z=34300 hdg=225 type=sbd count=5 job=strike alt=4300 skill=0.6 tx=-3600 tz=13600 name="Dauntless"
item kind=flight side=ijn x=-4000 z=10000 hdg=60 type=a6m count=4 job=cap alt=3000 skill=0.55 name="Shotai"
```

## The damage model

There are no hit points. Each part of the airframe is a box in the body frame. A round walks through the boxes it
crosses, losing penetration as it goes, and armour plate or bullet-resistant glass can stop it. Each part reacts in
its own way:

* Holed skin adds drag and loses lift.
* A nicked spar lowers the load the panel can carry, so a hard pull can fold the wing.
* Holed tanks leak, unless they are self-sealing (US types are, Japanese types are not).
* Incendiaries start fires that burn through spars.
* A holed oil system starves the bearings until the engine seizes.
* Cut cables let a control surface trail free.
* Severed parts come off, show up as tumbling debris, and move the centre of gravity.

The pilot can be wounded and can black out or red out under g. Ships take bomb and torpedo hits, burn, flood and
sink, and bomb holes close their flight deck until the repair parties plank them over. The `Tab` panel shows all
of it for your aircraft, or for the one you are watching with `F7`.
