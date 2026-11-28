# Security and recovery

The GUI runs under the device user's real and effective identity. Keep APPLaunch configured to start it as that user. Monitoring, selecting a value, cancelling a dialog and changing the theme require no tuning grant.

| Operation | Authority | Scope |
|---|---|---|
| Apply a CPU profile | `zpm-tuning` | One of five verified configurations on the supported policy, up to 1 GHz |
| Set or disable a boot preference | Both `zpm-boot-tuning` and `zpm-tuning` for normal boot management | One device-wide versioned preference in `/etc/zero-performance/boot-profile.conf` |
| Save VideoMem | `zpm-videomem` | One global `gpu_mem` value on the validated VFAT boot mount |
| Apply the saved profile at boot | Root-only systemd oneshot | Revalidates issuer enrollment and delegates to the runtime CPU helper |

The GUI runs fixed helpers via pkexec with structured arguments. Each Polkit action identifies its root target and executable. The helpers validate inputs and device state independently. An explicitly enrolled user's other processes have the same narrow grant. GUI confirmation and the 16 MiB acknowledgement prevent accidental requests in their respective interfaces. Administrators control membership, files, executable ownership and service enablement.

## CPU and boot preferences

The runtime helper serializes its transactions, reads effective CPUFreq limits, checks stores and attempts verified compensation on failure. Kernel QoS requests can be delayed or masked. Observable limits cannot establish the exact state of hidden requests. External administrators and other power managers can change the policy independently.

**On exit 5 or unresolved CPU recovery**, stop further CPU requests. Preserve the boot-scoped recovery marker at `/run/zpm-cpu-profile.recovery` and all lock inodes. Keep or establish a persistent mask on `zpm-apply-boot-profile.service`, or securely disable the saved preference before a separately authorized known-default recovery boot. Check unit state and any pending operation before maintenance. On the tested unit verify the rebooted manufacturer policy is `ondemand 600000 1000000` before restoring access. Power loss clears volatile state while a saved preference may survive. Rebooting with boot tuning enabled can reapply it.

The optional boot service starts disabled. When enabled, it runs once after multi-user.target. A missing or disabled preference causes no CPU mutation. A malformed, insecure or unauthorized preference fails closed. Before revocation, use the disable, verify, revoke, disable and verify procedure and refresh actual process credentials. Out-of-band group edits can leave stale processes or a saved issuer that becomes eligible again upon re-enrollment or matching account reuse. [Administrator procedure](docs/README.Debian)

## VideoMem

The helper validates the carrier, VFAT mount, file and supported layout. It replaces only the allowlisted value, first preserving and synchronizing the previous configuration on the root filesystem. Keep a known-good off-device copy before editing boot media. The lock coordinates ZPM requests. A separate administrator editing the file can race it, and VFAT power-loss durability remains unqualified.

**After exit 5, interruption or an inspection warning, stop writes and postpone reboot.** The GUI blocks further VideoMem changes for that session. Restarting it cannot establish a safe outcome. A later save can overwrite the single backup.

1. Preserve the contents of `/boot/firmware/config.txt` and `/var/lib/zpm-videomem.previous`. An administrator should exclude other editors, hold the existing `/run/zpm-videomem.lock` using flock, and verify file types, ownership and mount identity.
2. Compare both files with the known-good copy and determine which bytes are safe for this device, including any independent changes. A full-file recovery requires explicit administrator approval.
3. If recovery is necessary, write the verified bytes into a freshly and exclusively created file on the same boot mount. Synchronize, compare, rename over the target, synchronize the filesystem and reopen and compare the final bytes. On error, preserve evidence and use separate access to the media as needed. Keep the lock inode. Reboot only after independent verification and operator approval.

## Reporting a problem

Use GitHub Issues for nonsensitive bugs. Omit credentials, private logs and identifiers. For a sensitive concern, contact the maintainer at loodendevelopment@duck.com with a short description and arrange a suitable exchange before sharing sensitive details. This is the project's general maintainer contact. [Project issues](https://github.com/looden-development/zero-performance-manager/issues)
