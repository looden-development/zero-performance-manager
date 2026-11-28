# Architecture and build notes

The device executable runs an LVGL 9.5 framebuffer UI. The SDL desktop frame shares its model, screen code and keyboard actions. The LVGL delay callback sleeps between ticks. Linux evdev ownership prevents a held navigation key being interpreted a second time by the launcher.

| Source | Responsibility |
|---|---|
| `src/app`, `src/view`, `src/viewmodel`, `src/reactive` | Lifecycle, keyboard release gating, rendering, focus, selection, confirmation and asynchronous operation results |
| `src/model`, `src/platform` | Read-only telemetry, fixed-capacity histories, mock measurements, child lifecycle and independent effective/configured readback |
| `src/helper`, `src/cpufreq` | One-shot supported CPU transactions, serialization, bounded convergence, rollback and recovery gate |
| `src/boot`, `boot-integration` | Serialized device-wide configuration, current issuer verification and single runtime-helper call from the optional boot service |
| `src/videomem`, `authorization` | Firmware configuration validation, byte-preserving edit, backup and dedicated permission boundary |
| `cmake`, `config` | Toolchain, package manifest, Debian lifecycle scripts, APPLaunch entry template and GUI defaults |
| `tests` | Model, rendering, input, authorization and isolated file/transaction fixtures |

The CPU/RAM ring occupies 976 bytes for 60 entries including its bookkeeping on the characterized architectures. Energy consumes fresh battery observations approximately every five seconds. Discharge integration uses elapsed monotonic time and valid consecutive discharging intervals. Missing readings remain unavailable. There is no periodic logging to storage. The UI waits for outstanding authorized operations during normal exit.

## Building with previously obtained inputs

For an offline desktop configuration, supply a local LVGL v9.5.0 source checkout to the desktop preset. For ARM, also populate the preset's default `.cache/sdk_bsp-src` and supply the fmt source checkout (tag 10.1.1) if needed. Example for an isolated ARM build:

```bash
cmake --preset cp0-cross \
  -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
  -DFETCHCONTENT_SOURCE_DIR_LVGL="$LVGL_SOURCE" \
  -DFETCHCONTENT_SOURCE_DIR_FMT="$FMT_SOURCE"
cmake --build --preset cp0-cross-rel
```

Set both shell variables to the absolute paths of your own checkouts. Keep the BSP at the default path for compiler probes in nested CMake configurations. The cross preset uses Ninja Multi-Config and the software framebuffer backend. The SDK contains target headers, libraries and startup objects. Obtain the sysroot from the vendor separately. On Debian the ARM compiler executables are `aarch64-linux-gnu-gcc` and `aarch64-linux-gnu-g++`.

Run `cpack --preset cp0-cross-deb` after the Release cross build to generate the ARM64 package under `dist/`. The reviewed cross-build source inputs were LVGL v9.5.0 (85aa60d18b3d5e5588d7b247abf90198f07c8a63) and fmt 10.1.1 (f5e54359df4c26b6230fc61d38aa294581393084). Use a neutral source root for distribution builds because the executable includes its source assets path. Build reproducibility has not been established.

## Desktop simulator assets

The SDL simulator loads the light and dark Cardputer Zero shells during display initialization. Its rendering tests use that display too. Configuration, compilation and test discovery can run without the artwork. The native framebuffer application uses neither shell. Obtain the originals independently from the upstream CardputerZero/Template revision below. Their redistribution terms, including the embedded colour profiles, remain unconfirmed. Keep local copies out of release archives.

From the root of your source checkout, run:

```bash
(
  set -eu
  upstream=https://raw.githubusercontent.com/CardputerZero/Template/d7b827be7fecd6efedf1de9ac51f7886ddf9f477/assets/images
  mkdir -p assets/images
  cd assets/images
  curl --fail --location --output cp0-dark.png "$upstream/cp0-dark.png"
  curl --fail --location --output cp0-light.png "$upstream/cp0-light.png"
  sha256sum --check <<'SUMS'
a166d749a909d6151d4bffc9258db810cac0c564f33e7b221619116182ebe4c9  cp0-dark.png
a09fe2f8727315b872301f64fce814f3e5309ca6e8a61f6b5e8638548545fef2  cp0-light.png
SUMS
)
```

Both paths are ignored by Git. [Upstream image directory at the verified revision](https://github.com/CardputerZero/Template/tree/d7b827be7fecd6efedf1de9ac51f7886ddf9f477/assets/images)
