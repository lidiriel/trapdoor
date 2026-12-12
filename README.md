# Zephyr workspace: Seeed XIAO nRF52840 (BLE / Sense)

This west workspace builds Zephyr applications for the **Seeed Studio XIAO nRF52840**
(Zephyr board `xiao_ble`) and the **XIAO nRF52840 Sense** (`xiao_ble/nrf52840/sense`)
from VS Code.

| Component     | Version / location                                   |
|---------------|------------------------------------------------------|
| Zephyr        | v4.3.0, in `deps/zephyr` (pinned in `manifest/west.yml`) |
| Zephyr SDK    | 0.17.4, in `~/zephyr-sdk-0.17.4`                      |
| Python + west | `.venv/` in this workspace (system Python 3.13)      |
| CMake, Ninja, dtc | system packages (`/usr/bin`)                     |

## Layout

```
workspace-west/
├── .venv/            Python virtual env (west + Zephyr Python requirements)
├── .vscode/          VS Code settings, tasks, debug and IntelliSense config
├── .west/config      marks this folder as a west workspace
├── manifest/west.yml west manifest (Zephyr version + allowed modules)
├── deps/             Zephyr and its modules (fetched by `west update`)
├── trapdoor/         trapdoor + screen controller (main project)
├── blinky/  lsm6dsl/  threads/   sample applications
└── README.md
```

Each application builds into its own `<app>/build/` directory.

## One-time setup (from scratch)

You only need these steps on a new machine or after breaking the environment.

1. **System packages** (Debian):
   ```sh
   sudo apt install git cmake ninja-build gperf ccache dfu-util device-tree-compiler \
                    python3-dev python3-venv python3-pip xz-utils file make wget
   ```

2. **Zephyr SDK** (toolchain): install 0.17.4 into `~/zephyr-sdk-0.17.4`, then register
   its CMake package:
   ```sh
   cd ~/zephyr-sdk-0.17.4 && ./setup.sh -t arm-zephyr-eabi -c
   ```

3. **Python venv and west**, from the workspace root:
   ```sh
   python3 -m venv .venv
   source .venv/bin/activate
   pip install west
   west update                     # fetches deps/ according to manifest/west.yml
   pip install -r deps/zephyr/scripts/requirements-base.txt \
               -r deps/zephyr/scripts/requirements-build-test.txt \
               -r deps/zephyr/scripts/requirements-run-test.txt
   ```

4. **VS Code extensions**:
   - *C/C++* (`ms-vscode.cpptools`): IntelliSense
   - *Cortex-Debug* (`marus25.cortex-debug`): optional, only for SWD debugging
   - *DeviceTree for Zephyr*: optional, syntax support for `.overlay` / `.dts`

   *CMake Tools* may stay installed, but it is disabled for this workspace (see below).

> **Note:** the earlier setup used the Zephyr Workbench venv in `~/.zinstaller/.venv`,
> which was built on an Anaconda Python 3.12 that is no longer installed, so `west`
> there fails with `bad interpreter`. This workspace no longer depends on it.

## VS Code configuration (`.vscode/`)

### `settings.json`
- **Disables CMake Tools auto-configure.** Zephyr must be configured through
  `west build`. When CMake Tools runs CMake directly, it picks the wrong compiler
  (`arm-none-eabi-gcc`) and leaves a broken `build/` at the workspace root.
- **Sets the integrated terminal environment** (`PATH` with `.venv/bin`, `ZEPHYR_BASE`,
  `ZEPHYR_SDK_INSTALL_DIR`), so `west` works in any new terminal without activating anything.
- Points the Python extension at `.venv`, maps `*.overlay`/`*.conf` to the right languages,
  and excludes `build/`, `deps/`, `.venv/` from file watching and search.

### `tasks.json`: run with `Ctrl+Shift+B` or *Terminal → Run Task…*
Each task first asks for the **application** and the **board**:

| Task | Command |
|------|---------|
| **West: Build** (default, `Ctrl+Shift+B`) | `west build -b <board> -d <app>/build <app>` |
| West: Pristine build | the same, with `-p always` (use it after changing board or overlays) |
| West: Flash (UF2) | `west flash -r uf2 -d <app>/build` |
| West: Flash (J-Link SWD) | `west flash -r jlink -d <app>/build` |
| West: Menuconfig | `west build -d <app>/build -t menuconfig` |
| Serial monitor | `python -m serial.tools.miniterm /dev/ttyACM0 115200` |

The same environment variables as the terminal are set in the tasks' `options.env`.

### `c_cpp_properties.json`
One IntelliSense configuration per application (`trapdoor`, `blinky`, `lsm6dsl`,
`threads`), each reading `<app>/build/compile_commands.json`, which `west build` generates.
**Build the app once**, then select its configuration in the status bar (bottom right,
next to "C"). Includes, defines and Kconfig macros then resolve correctly.

### `launch.json`
A *Cortex-Debug* configuration for a **J-Link** probe (with Zephyr thread awareness) using
the SDK's `arm-zephyr-eabi-gdb`. Debugging needs an SWD probe soldered or pogo-pinned to the
SWD pads on the bottom of the XIAO. USB-C alone cannot debug.

## Daily workflow

1. Open the `workspace-west` folder in VS Code.
2. `Ctrl+Shift+B` → choose the app and `xiao_ble` (or `xiao_ble/nrf52840/sense`).
3. Flash over USB (the board ships with the Adafruit UF2 bootloader):
   - **double-tap the reset button**; the board mounts as a USB drive
     (`XIAO-SENSE` / `XIAO BOOT`) and the LED pulses;
   - run the task **West: Flash (UF2)**, or copy `<app>/build/zephyr/zephyr.uf2` onto
     the drive by hand.
4. Open the **Serial monitor** task if the app enables USB CDC-ACM console output.

From a terminal, the same steps are:
```sh
west build -b xiao_ble -d blinky/build blinky
west flash -r uf2 -d blinky/build
```

## Adding a new application

1. Copy an existing app folder (e.g. `cp -r blinky my_app`, then delete `my_app/build`).
2. Add `my_app` to the `options` of the `app` input in `.vscode/tasks.json` and
   `.vscode/launch.json`, and add a matching entry to `.vscode/c_cpp_properties.json`.
3. Board-specific tweaks go in `my_app/boards/xiao_ble.overlay` and
   `my_app/boards/xiao_ble.conf`.

## Troubleshooting

- **`west: command not found`**: open a *new* terminal (the env applies to new
  terminals only), or run `source .venv/bin/activate`.
- **IntelliSense red squiggles everywhere**: build the app, then select its C/C++
  configuration in the status bar.
- **`/dev/ttyACM0` permission denied**: your user must be in the `dialout` group
  (already the case here).
- **UF2 flash says no drive found**: double-tap reset again; the bootloader drive must be
  mounted (check with `lsblk`).
- **Need modules that are not fetched** (e.g. `mbedtls` for Bluetooth crypto): add them to
  `name-allowlist` in `manifest/west.yml`, then run `west update`.
