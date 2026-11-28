# Zero Performance Manager

Zero Performance Manager is a keyboard-driven system monitor and tuning utility for the **M5Stack Cardputer Zero**. It shows what the CPU, memory and battery are doing on the native 320 × 170 display. You can use every monitoring page without granting permission to change the device.

Looden Development tested the ARM64 application on the Raspberry Pi Compute Module 0 (512 MiB), with the original M5Stack Debian 13.7 image, kernel 6.18.39+rpt-rpi-v8 and APPLaunch. The desktop SDL build provides a hardware simulator. The Preview 3 Debian package targets this device and OS.

![Monitor showing four CPU cores, temperature, memory and one minute of history in the dark theme](screenshots/monitor-dark.png)
![The same Monitor fixture in the light theme](screenshots/monitor-light.png)

## Using the application

| Key | Action |
|---|---|
| 4 | Monitor |
| 6 | Switch light or dark theme |
| 8 | Open CPU Tuning. Press again to alternate between CPU and VideoMem |
| 9 | Open Battery. Press again to alternate between Battery and Energy |
| ← / Z, → / C | Change the selected setting or move between columns |
| ↑ / F, ↓ / X | Move focus |
| Enter | Activate the focused action. Release and press again to confirm |
| 0 | Open Restore Default on the current tuning page |
| Esc | Cancel or return to Monitor. On Monitor, hold for three seconds to exit. Release early to cancel |
| F1 / 7 | Keyboard help |

The device uses an exclusive keyboard grab. While ZPM owns the keyboard, its visible exit countdown handles Esc. Normal exit returns keyboard control to APPLaunch.

### CPU Tuning

Selection is a preview. **Apply now** changes the current policy. **Set boot profile** saves a device-wide preference. **Disable boot profile** leaves the current policy in effect. **Restore Default** disables the preference and applies Balanced. The display reads the effective policy independently.

| Profile | Governor | MHz | Use |
|---|---|---:|---|
| Max Battery | powersave | 600 | Hold the lowest supported clock |
| Eco | conservative | 600–800 | Limit the ceiling and scale gradually |
| Balanced | ondemand | 600–1000 | General use and the observed manufacturer default |
| Power | ondemand | 800–1000 | Keep a higher minimum |
| Performance | performance | 1000 | Request the highest supported clock |

Power and Performance can increase heat and battery drain. In a four-worker SHA-256 test, Max Battery drew the least power under load but took longer and used more energy per completed task than Balanced. Application workload matters.

![Light CPU Tuning with separate active, selected and boot profiles](screenshots/cpu-light.png)

### VideoMem

VideoMem shows the firmware's active split, the saved setting and your selection separately. Choose 16, 32, 64, 96 or 128 MiB. Saving changes only the supported global `gpu_mem` assignment. **Restore Default** selects 128 MiB and preserves CMA and unrelated boot parameters. A known difference between active and configured values requires a separately authorized reboot.

**16 MiB disables camera discovery and capture on the tested OS.** It requires an extra confirmation. Still-image capture at 1920 × 1080 worked at all four larger settings. HDMI, hardware codecs and other camera modes remain unqualified.

![VideoMem showing an active 128 MiB split and 32 MiB configured for the next boot](screenshots/videomem-dark.png)

### Battery and Energy

Battery shows BQ27220 state of charge, status, voltage, signed current, temperature, cycles and full/design capacity. Monitor samples once per second and keeps 60 CPU/RAM samples. Battery observations refresh about every five seconds. Energy shows signed battery-side power (voltage × current), a 60-second average, five minutes of power history and session discharged Wh. Positive current means charging on the tested unit. Zero is a valid reading. The gauge's separately reported average power can lag a change of state.

Runtime uses reported SOC, full capacity and a minute of continuous discharge at a sufficient load. If the gauge's charge ratio differs from reported SOC by more than ten percentage points, the estimate uses the lower remaining-charge figure and shows **Low confidence**. During charging, the time estimate comes from the gauge when available. Runtime, charge completion time and accumulated Wh lack independent long-duration calibration. Telemetry history stays in RAM.

![Battery 1/2 showing reported state of charge, voltage, current and battery temperature in the light theme](screenshots/battery-light.png)
![Estimated discharge runtime and five-minute power history](screenshots/energy-dark.png)
![Native gauge charge-time estimate in the light theme](screenshots/charging-light.png)

These native UI captures use test readings.

## Install a local Debian package

On the supported ARM64 device, obtain the approved release asset and compare its SHA-256 with the published digest before installing. Use the ARM64 package and the matching SHA256SUMS supplied with the release. In their download directory:

```bash
deb=zero-performance-manager_0.1.0~preview3_arm64.deb
grep -F "  $deb" SHA256SUMS | sha256sum --check - &&
  sudo apt install "./$deb"
```

Start **Zero Performance Manager** from APPLaunch as the ordinary user. Installing over an unmanaged development trial requires separate reconciliation. Before any package maintenance, close ZPM, let helper requests finish and check for a pending or running boot job. Resolve any inspection warning first.

## Explicit authorization

**A fresh installation is read-only. Installing the package grants no additional privileges to any user.** The installer creates three authorization groups and leaves the boot service disabled. An administrator may grant individual capabilities. Run only the approved lines in the intended ordinary user's login shell, where `$USER` names that account.

```bash
sudo gpasswd -a "$USER" zpm-tuning
sudo gpasswd -a "$USER" zpm-boot-tuning
sudo gpasswd -a "$USER" zpm-videomem
```

Runtime CPU control requires `zpm-tuning`. Persistent CPU preferences require **both CPU groups**. VideoMem is independent. Other processes of an enrolled account can also invoke the corresponding restricted helper.

Close ZPM and save the user's work. Close stale SSH and graphical sessions. From an **independent administrator session**, arrange a complete logout of the affected account, including its systemd user manager. An administrator can use `sudo loginctl terminate-user ACCOUNT` after substituting the intended account and coordinating the interruption of all its sessions. Log back in. In the fresh ordinary user's session, identify the real APPLaunch service and check its live groups:

```bash
id
getent group zpm-tuning zpm-boot-tuning zpm-videomem
systemctl --user list-units --type=service
read -r -p 'Actual APPLaunch user unit: ' launcher
pid=$(systemctl --user show -p MainPID --value "$launcher")
test "$pid" -gt 1 && ps -p "$pid" -o pid=,user=,comm= &&
  grep -E '^(Uid|Gid|Groups):' "/proc/$pid/status"
```

Compare the numeric GIDs against the intended grants. An existing process retains its old credentials. Check other surviving processes of the account after revocation.

Saving a boot preference and enabling the boot service are independent decisions. After explicit approval, enable the late-startup oneshot for future boots with `sudo systemctl enable zpm-apply-boot-profile.service`. An administrative mask requires separate review before unmasking. The service runs once and later system writers can change the policy.

### Revoke access

Before removing either CPU grant from a preference issuer, close ZPM, quiesce writers and coordinate the device-wide preference. From the independent administrator session, disable the service if enabled, retain or establish a persistent mask, and verify masked, inactive and no pending job. With the helper still installed, run the checks below. Stop if any check fails.

```bash
unit=zpm-apply-boot-profile.service
systemctl is-enabled "$unit"
# If enabled, disable the unit first. Preserve an existing persistent mask.
# sudo systemctl disable "$unit"
sudo systemctl mask "$unit" &&
  test "$(systemctl show "$unit" -p LoadState --value)" = masked &&
  test "$(systemctl show "$unit" -p ActiveState --value)" = inactive &&
  jobs=$(systemctl list-jobs --no-legend "$unit") && test -z "$jobs"
```

From the same independent administrator session:

```bash
read -r -p 'Actual enrolled account: ' account
pref=/etc/zero-performance/boot-profile.conf
verify_disabled() {
    sudo sh -ec '
        p=$1
        test ! -L "$p"
        if test -e "$p"; then
            test -f "$p"
            printf "v1 disabled\n" | cmp - "$p"
        fi
    ' sh "$pref"
}
sudo env -u PKEXEC_UID /usr/libexec/zero-performance/zpm-boot-config disable &&
  verify_disabled &&
  sudo gpasswd -d "$account" zpm-boot-tuning &&
  sudo env -u PKEXEC_UID /usr/libexec/zero-performance/zpm-boot-config disable &&
  verify_disabled
```

Stop on failure and inspect. For any remaining grants you intend to revoke, use `sudo gpasswd -d "$account" zpm-tuning` and/or `sudo gpasswd -d "$account" zpm-videomem`. The latter may also be revoked independently. Refresh sessions, verify the real APPLaunch groups, and confirm denial. The packaged guide includes the unit checks and the procedure for retained preferences. [Administrator guide](docs/README.Debian)

## Upgrade, remove and reinstall

An in-place APT upgrade preserves explicit grants, preference and service enablement. Package maintenance does not apply settings, run the startup helper, restart APPLaunch or reboot. After quiescing the application and boot job, use `sudo apt remove zero-performance-manager` to remove the application. Use `sudo apt purge zero-performance-manager` to remove its packaged GUI conffile as well.

Both leave administrator-managed groups, memberships, preference, locks, firmware configuration and backup in place. Removal drops ordinary unit enablement. Clean reinstalls check retained credentials and configuration before unpacking. For a fresh read-only reinstall, disable and verify the preference and revoke all grants **before removal**, then refresh sessions and verify that no primary or live process grants remain. Follow the retained-state procedure if the application was already removed. [Package lifecycle and recovery](docs/README.Debian)

## Resource use on hardware

On the VideoMem page with Balanced and 128 MiB GPU memory, one physical idle run measured **1.000% mean CPU** and **1.200% peak** of one logical core, **10,524 KiB RSS**, **7,584 KiB PSS** and **0 KiB application swap**. Measurement followed 15 seconds of settling and used twelve five-second intervals, excluding the initial snapshot. This describes that page, configuration and measurement window.

## Build from source

Use CMake 3.31 or later, Ninja, Git and GCC/G++ with C++17 support. On Debian 13 x86-64, the desktop build needs PNG, JPEG, FreeType, SDL2, fmt and zlib development packages. Install Node.js to register the JavaScript authorization fixtures. For the interactive simulator and rendering tests, first obtain the two upstream shell images as described in the [desktop asset instructions](docs/architecture.md#desktop-simulator-assets). Building the native device application requires neither image. From the source root:

```bash
sudo apt install build-essential cmake ninja-build git pkg-config libpng-dev libjpeg62-turbo-dev libfreetype-dev libsdl2-dev libfmt-dev zlib1g-dev nodejs
cmake --preset linux-x86-64
cmake --build --preset linux-x86-64-rel
SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software ctest --test-dir build/linux-x86-64 -C Release --output-on-failure
./build/linux-x86-64/Release/zero-performance-manager --mock
```

For the framebuffer device build, use Debian 13.7, GCC 14.2 AArch64 cross tools and the v0.0.4 Cardputer Zero BSP. The preset obtains the vendor's `sdk_bsp.tar.gz` when its sysroot is absent. Alternatively obtain the same archive directly and extract its sysroot into `.cache/sdk_bsp-src` so `usr/include` and `usr/lib` exist there. Keep dependencies outside version control. CMake fetches LVGL v9.5.0 and uses fmt tag 10.1.1 when the sysroot lacks fmt. Building with existing checked-out dependencies is described in the architecture notes. [Vendor BSP release](https://github.com/CardputerZero/M5CardputerZero-UserDemo/releases/tag/v0.0.4)

```bash
sudo apt install gcc-aarch64-linux-gnu g++-aarch64-linux-gnu
cmake --preset cp0-cross
cmake --build --preset cp0-cross-rel
```

The ARM64 GUI and helpers are produced under `build/cp0-cross/Release/`. Run `cpack --preset cp0-cross-deb` from the source root to package the Release build. [Architecture and build notes](docs/architecture.md)

## Licence, security and feedback

Zero Performance Manager is developed by **Looden Development** using the M5Stack Cardputer Zero template, LVGL, fmt and the typefaces and libraries credited in the notices. Original ZPM contributions are licensed under MIT. The project owner confirms that the launcher icon was AI-generated for ZPM. [ZPM licence](LICENSE) · [Template licence](LICENSES/M5Stack-Template.txt) · [Third-party notices](THIRD_PARTY.md) · [Security and recovery](SECURITY.md)

Use GitHub Issues for feature requests, usability feedback and nonsensitive bug reports. Remove account details, credentials and private logs before posting. The public maintainer contact is loodendevelopment@duck.com. [Project issues](https://github.com/looden-development/zero-performance-manager/issues)
