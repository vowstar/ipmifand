# ipmifand

A small C daemon that drives Supermicro IPMI fan zones from CPU and disk
temperatures. It is a single INI-configured binary with no link-time
dependency beyond libc.

## Profiles

Choose by the DMI model printed by:

```sh
cat /sys/class/dmi/id/board_vendor /sys/class/dmi/id/board_name
```

| Profile | Required baseboard | Controller contract | Duty |
|---|---|---|---|
| `supermicro_x10drc` | Supermicro X10DRC | v0.2 command templates | 0..255 raw byte |
| `supermicro_x10dru-i+` | Supermicro X10DRU-i+ | built-in verified dual-zone controller | 0..100 percent |

`profile = supermicro_x10dru-i+` enables the fail-safe controller for the
Supermicro X10DRU-i+:

- Waits internally for `/dev/ipmi0` and the BMC, with no network dependency.
- Pins every BMC read and write to `ipmitool -I open -d 0`: CPU temperature,
  fan RPM, fan mode, and both zone duties all use the local KCS device.
- Serializes mode and zone writes with the X10DRU-i+ BMC settle interval, then
  requires readback of Full mode and both requested duties.
- Starts in Full mode with zone 0 and zone 1 at 100%.
- Requires consecutive complete CPU, disk, fan RPM, and duty-readback samples
  before lowering fan speed.
- Calculates independent CPU and disk requests, then applies their maximum to
  both zones. This does not assume a chassis-specific physical zone mapping.
- Limits X10 PWM duty to 0 through 100 and rejects invalid configuration.
- Requires each temperature curve to rise monotonically and end at 100% duty.
- Raises speed immediately. A decrease requires configurable temperature
  hysteresis, a stability delay, and a fresh complete health sample.
- Forces both zones to 100% after a required sensor, disk, RPM, command, write,
  or readback failure. External command timeouts kill the whole process group.
- Leaves verified Full mode with both zones at 100% whenever the daemon is no
  longer actively controlling the X10DRU-i+ profile.

`profile = supermicro_x10drc` selects the command-template controller for the
Supermicro X10DRC deployment. It supports `[cpu]`, `[peri]`, `fan_cmd`,
`restore_cmd`, and 0 through 255 PWM curves.

A v0.2 configuration without `profile` keeps its original command-template
behavior and automatic `/sys/block` disk discovery. It is not silently relabeled
as X10DRC and therefore has no DMI model gate. After verifying the board, add
`profile = supermicro_x10drc` to opt into the explicit model contract.

## Build and test

```sh
make clean && make
make check
./ipmifand -h
./ipmifand -V
./ipmifand -n -c conf/ipmifand.conf
```

`make check` covers curve evaluation, bounded process execution, the observed
Supermicro SDR fan format, RPM failure, strict CPU output, four required disks,
X10 mode/duty readback with a fake IPMI backend, and v0.2 config compatibility.
It also rejects systemd units with network, device, or service dependencies and
checks that the daemon is attached directly to `sysinit.target`.
The `-n` path is one-shot and executes no `ipmitool` or `smartctl` command.
The X10DRU-i+ config accepts no `source`, `sensor_cmd`, `fan_cmd`, or
`restore_cmd`. The profile itself fixes CPU sensor reads to local IPMI and
disk-temperature reads to SMART. Command templates remain only for X10DRC and
v0.2 compatibility.

External commands are bounded in v0.3. The X10DRU-i+ sample uses a four-second
timeout. X10DRC and v0.2 configurations that omit `command_timeout` receive the
more tolerant 30-second default for BMC network commands.

## Install

```sh
sudo make install
sudo systemctl daemon-reload
sudo systemctl enable --now ipmifand.service
```

There is exactly one daemon and one service. The configuration `profile` is the
only hardware-behavior selector; the unit never names or assumes X10.

The complete unit is attached directly to `sysinit.target`. It declares no
`After=`, `Wants=`, or `Requires=` relationship with networking, D-Bus, a
device unit, or another business service. With `Type=simple`, PID 1 continues
boot as soon as it forks the service process; it does not wait for BMC
readiness. For `supermicro_x10dru-i+`, the daemon itself loads `ipmi_si` and
`ipmi_devintf`, polls `/dev/ipmi0`, and verifies the local BMC before it
establishes Full/100. If local IPMI is not ready, the daemon exits and systemd
retries it. Once Full/100 is verified, later sensor or disk failures leave that
fail-safe state in place. Command-template profiles retain their existing
runtime behavior.

PID 1 still supplies its normal infrastructure relationships to the service
slice and journal socket. Both are early system units with
`DefaultDependencies=no`; neither traverses `sysinit.target`, `basic.target`,
D-Bus, or networking. The executable, configuration, tools, and modules must
be available from the root filesystem, while `/run`, `/dev`, `/proc`, and
`/sys` must already exist.

The unit deliberately does not use `dev-ipmi0.device`: older systemd/udev
installations may not expose the character device as an active systemd device
unit even when `/dev/ipmi0` exists. It also does not use `PrivateTmp`, whose
implicit dependency on `systemd-tmpfiles-setup.service` is unnecessary here.
The process records its active profile in a root-only `/run` marker. Abnormal
systemd cleanup uses that marker rather than rereading a possibly changed
configuration, and sends X10DRU-i+ raw commands only for the process that
actually ran that profile.

Version 0.3.0 documented an optional host drop-in at
`/etc/systemd/system/ipmifand.service.d/early-start.conf`. That file is
administrator-owned and package upgrades do not remove it. Before enabling
0.3.1, compare it with the v0.3.0 example, remove it if it is unchanged, run
`systemctl daemon-reload`, and re-enable `ipmifand.service` so the only enable
link is under `sysinit.target.wants`.

Files installed:

| Path | Source |
|---|---|
| `$(PREFIX)/bin/ipmifand` | `ipmifand` |
| `$(UNITDIR)/ipmifand.service` | the only service unit |
| `$(SYSCONFDIR)/ipmifand/ipmifand.conf` | sample config |

An existing config is never overwritten. A new sample is installed as
`ipmifand.conf.new`.

## Runtime dependencies

- `ipmitool`
- `smartmontools`
- Linux local IPMI support and `/dev/ipmi0` for `supermicro_x10dru-i+`

The daemon runs as root because local IPMI and raw disk access require it. The
X10DRU-i+ profile never needs a BMC address, username, or password.

## X10DRU-i+ configuration

The shipped sample is a conservative dual-socket, four-disk, eight-fan profile.
Its validated baseline is 34%, and its CPU and disk curves rise to 100% at 65C
and 48C respectively. Review these required fields before activation:

```ini
[global]
profile               = supermicro_x10dru-i+
pwm_floor             = 34
expected_fans          = 8
fan_min_rpm            = 500
startup_valid_samples = 3
down_hysteresis        = 2
down_delay             = 60

[cpu]
expected_readings = 2

[peri]
expected_disks = 4
devices = /dev/sda /dev/sdb /dev/sdc /dev/sdd
```

Every listed disk must return a plausible SMART temperature. Every expected fan
must appear as healthy and report at least `fan_min_rpm`. Missing devices do not
silently disappear from control authority. Disk temperatures use `smartctl`
because ATA/NVMe SMART data is not exposed through `/dev/ipmi0`.

## CLI

```text
-h, --help          show help
-c, --config PATH   configuration file
-n, --dry-run       validate and log one cycle without hardware access
-v, --verbose       verbose logging
-V, --version       print version and exit
    --check-config  validate configuration without hardware access
    --check-platform  verify profile against DMI without fan writes
    --service-cleanup RESULT  profile-aware systemd cleanup helper
```

`--service-cleanup` is an internal systemd helper. On a failed service result it
uses the active-process marker: `supermicro_x10drc` sends no built-in X10DRU-i+
raw commands, while `supermicro_x10dru-i+` establishes verified Full mode with
both zones at 100%. A successful result is already handled by the main process.

## Debian package

Tagged releases attach an amd64 `.deb` built in Ubuntu 20.04 for compatibility
with that system and newer Debian-family distributions. Installing the package
adds the daemon, the single early-boot unit, and the conffile. It does not
enable or start the service. Review `/etc/ipmifand/ipmifand.conf` before
activation.

The Makefile remains `DESTDIR`, `PREFIX`, `SYSCONFDIR`, and `UNITDIR` aware for
other packagers. A package can stage files without maintainer-side systemd
calls, for example:

```sh
make DESTDIR="$pkgdir" PREFIX=/usr SYSCONFDIR=/etc \
     UNITDIR=/lib/systemd/system install
```

Do not run `systemctl` from the package build.

## Hardware compatibility

The profile names match the DMI baseboard model reported by
`dmidecode -s baseboard-product-name`. `supermicro_x10dru-i+` uses only
`/dev/ipmi0` for BMC sensor reads and raw frames, with strict 0 through 100
percentages. `supermicro_x10drc` retains the
v0.2 command-template and 0 through 255 contract. The daemon rejects a profile
whose model does not match the running machine.

## Third-party libraries

| Path | Library | License |
|---|---|---|
| `third_party/inih/` | benhoyt/inih | BSD-3-Clause |
| `third_party/argparse/` | cofyc/argparse | MIT |

Vendored files retain their upstream license texts and headers.

## License

MIT. See `LICENSE`.
