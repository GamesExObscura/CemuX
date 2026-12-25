# CemuX v1.3.3 (Windows x64)

- Fixed a MotionPlus startup issue that could leave Wii Sports Club repeatedly asking you to pair an already connected Wii Remote Plus. CemuX now retries activation automatically if the gyroscope doesn’t start.

# CemuX v1.3.2 (Windows x64)

- Fixed Double Shot sending the TV and GamePad screens to a GamePad that was not connected, which made the game unusable. Double Shot now starts **off**.
- Added **Turn off Double Shot** to the setup dialog (**File > Double Shot > Set up/Pair...**). It restores normal controls and screens during play, with no confirmation and no game restart, and keeps your saved pairing.
- Earlier Double Shot host codes and device selections are ignored. Choose **Handheld PC** (new IP and code) or **GamePad** once in each installation. A GamePad that was already paired keeps its pairing, and no firmware update is needed.

# CemuX v1.3.1 (Windows x64)

- Bundles DoubleShot GamePad Edition 1.1.0: the **Pair GamePad** button is removed from the physical GamePad menu, and **Reconnect** and **Return to game** are wider.
- Pairing and re-sync stay in the emulator on the PC: **File > Double Shot > Set up/Pair... > GamePad**.
- No firmware flash and no re-pairing is required. No other changes from v1.3.0.

# CemuX v1.3.0 (Windows x64)

- GamePad pairing, automatic connection, touch, microphone, camera, rumble, motion, physical amiibo read/write and digital figures.
- Native HOME appears on both the TV and the GamePad.
- Fixed Double Shot controller remapping, saved-host connections and reconnect behavior.

See [GAMEPAD-EDITION.md](GAMEPAD-EDITION.md) for setup. **Physical amiibo writes pause emulation for several seconds. Keep the figure still until the game confirms completion; moving it early can corrupt its data** ([details](AMIIBO-WRITING.md)). Handheld PC functions are preserved. The DSi camera and Fit Meter IR bridge still need hardware confirmation.

# CemuX v1.2.1 Update (Windows x64)

- Added a **Pair Wii Remote (SYNC)** button in Input Settings for USB Bluetooth passthrough. It searches for 30 seconds with long scans; press the red SYNC button on the remote while it searches.
- Added an adapter status line under the adapter row, with a live countdown while the SYNC search runs.
- These two Input Settings changes are adapted from [LuismaSP89/Cemu](https://github.com/LuismaSP89/Cemu) (MPL-2.0). Thank you to LuismaSP89. See [CONTRIBUTORS.md](CONTRIBUTORS.md).
- No other behavior changes from v1.2.0.

# CemuX v1.2.0 Update (Windows x64, 2026-11-24)

- Fixed Wii Party U's secondary-module code invalidation without removing its videos.
- Improved Mario Party 10 joining after native HOME returns, stable remote ordering, saved-key handling and SYNC discovery. The game-specific join behavior is scoped to the tested US title.
- Corrected automatic Wii Remote assignments while Double Shot is connected, premature player LED changes, and A being filtered after it was held during connection. Existing live players and the GamePad seat are preserved.
- Corrected Double Shot saved-host startup, editable input-profile ownership, reconnect and native HOME/manual helper startup. Native HOME video/audio now reaches Double Shot and returns to game video on Resume.
- Retained the accepted speaker compatibility, MotionPlus/Nunchuk, game, NFC, camera, microphone, Cafe au Lait and Wii U/3DS Link work. No shared-kernel HOME redesign is included.
- Rebuilt the release with clean dependency inputs and compiler path mapping, rather than modifying diagnostic strings inside an executable. Settings, pairing, saves and accounts remain external and are not replaced.

**Credit:** the Mario Party 10 HOME re-report, USB Bluetooth SYNC window and link-key handling, remote name matching, rejected-key retention, bond-order slots and unknown-caller/clone-remote pairing changes in this release are adapted from [LuismaSP89/Cemu](https://github.com/LuismaSP89/Cemu) (MPL-2.0). Thank you to LuismaSP89. See [CONTRIBUTORS.md](CONTRIBUTORS.md).

DolphinBar and dedicated USB passthrough connection/SYNC/reconnect ordering were user-tested. Third-party Wii Remote pairing is now verified: a clone remote pairs and reconnects alongside three official remotes on a Nintendo/Broadcom adapter (057e:0305), as reported by LuismaSP89. The newest native HOME stream passed two automated real-title video/audio/resume cycles; a fresh Ally visual confirmation is still pending. Targeted tests are not a full gameplay replay of every supported title.

Run `tools/test-cemux-regressions.ps1` for the self-contained source checks. Pass `-Executable` with a rebuilt CemuX executable to include the native controller/profile/recompiler checks. These checks do not open physical controller providers or capture a camera/microphone.

# CemuX v1.1.0 (Windows x64)

- **Tekken Tag Tournament 2 Wii U Edition:** Fixed stale fighter costume previews when switching characters on the US and European v32 updates. The fix is automatic for matching game builds and textures.
- **Snoop Dogg stage:** Reduced excessive bloom on gold scenery when using Vulkan on the US and European v32 updates. CemuX applies the fix automatically; no graphics pack is needed.

Extract the complete ZIP before running `CemuX.exe`. The usual Cemu user-data location and your console language setting still apply.

# CemuX v1.0.0 (Windows x64)

CemuX is a Wii U emulator derived from Cemu (created by Exzap and the Cemu developers), with game fixes, native Wii U menu support, expanded Wii Remote support, amiibo, and a built-in link to AzaharX for Wii U / 3DS games.

## Updates

- Game compatibility improvements, including Watch Dogs, The Amazing Spider-Man, ZombiU, and NBA 2K13.
- Corrected Mii rendering and Smash portraits, plus improved Mario Kart 8 online-lobby lighting.
- Original HOME menu and game manuals, game closing/switching, and persistent Start in Wii U Menu support through supervised helper processes.
- Expanded Wii Remote, MotionPlus, and Nunchuk support, including hotplug, automatic controller allocation, battery reporting, and speaker audio. An optional 3 kHz compatibility mode is available; some speaker crackle remains.
- Bluetooth passthrough through a dedicated compatible USB Bluetooth adapter using WinUSB, alongside regular Bluetooth controllers. Supports multiple Wiimotes, persistent pairing, and power-off handling.
- Virtual Guitar Hero Live controller with configurable inputs; additional physical-guitar testing remains pending.
- Cafe au Lait setup: a companion Wii U app and an integrated CemuX importer transfer console system/account files into the correct locations, with restart support. Console file access is read-only.
- Native amiibo registration and writable BIN support. Wolf Link data saving and use is verified between Twilight Princess HD and Breath of the Wild. Animal Crossing: amiibo Festival is also verified.
- Per-game GX2 full-sync controls, corrected save timestamps, improved shutdown behavior, and smoother startup/game-list scrolling.

## Shared CemuX / AzaharX Link

- Native Tools > Wii U/3DS Link setup for same-PC and LAN connections, with IP-and-passphrase Host/Join controls. No separate launcher is required.
- Native Mii Maker transfers, Sonic Lost World RC-gadget transfers, and Sonic Boom progress-based unlocks between the two emulators.
- Smash Bros.: use AzaharX as a 3DS controller for CemuX and transfer custom fighters/Miis, including corrected Wii U portraits. Remote players need a separate screen-sharing app, such as Sunshine/Moonlight or Parsec, to see and hear the Wii U game.
- Monster Hunter 3 Ultimate: bidirectional save transfers and cross-emulator local multiplayer. Direct Internet connections are available experimentally; MH3U Internet gameplay has not been verified.
- Existing Azahar multiplayer rooms remain separate from the link, and Pretendo configuration is preserved. Configure Host/Join before launching the games.

## Notes

- Windows x64 only.
- No games, keys, firmware, console dumps, saves, or amiibo data are included. You need your own.
- CemuX uses Cemu's normal user-data location by default.
- Internal helper executables (`native-home`, `native-manual`, `cafe-au-lait`) keep their `Cemu_release.exe` names on purpose. Do not rename them.
- Setup guides are in the zip: `WIIU-3DS-LAN.txt`, `CAFE-AU-LAIT.txt`, `USB-BLUETOOTH-PASSTHROUGH.txt`.
- Licensed under MPL-2.0, as Cemu is. Cemu's license and credits are retained. CemuX is a separate build and is not an official Cemu release.
