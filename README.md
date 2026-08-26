# ipmifand

ipmifand reads CPU and disk temperatures and controls server fans through
IPMI. One binary and one `ipmifand.service` support every hardware profile.
The binary links only libc and runs `ipmitool` and `smartctl` as external
commands.

## Profiles

Select a profile from the DMI values reported by the board.

```sh
cat /sys/class/dmi/id/board_vendor /sys/class/dmi/id/board_name
```

| Profile | Required baseboard | Fan control | Duty range |
|---|---|---|---|
| `supermicro_x10drc` | Supermicro X10DRC | Configured command templates | 0 to 255 |
| `supermicro_x10dru-i+` | Supermicro X10DRU-i+ | Local IPMI with two verified zones | 0 to 100 percent |
| `asrockrack_x570d4u-2l2t` | ASRockRack X570D4U-2L2T | Local AST2500 IPMI commands containing sixteen bytes | 50 to 100 percent |

The named profiles require an exact DMI vendor and board match. A v0.2
configuration without `profile` keeps its command templates, automatic disk
discovery, and previous behavior without a DMI check.

The two local profiles included in the binary use `ipmitool -I open -d 0` through
`/dev/ipmi0`. They do not accept a BMC address or credentials.

| Event | Local profile behavior |
|---|---|
| Start | Apply 100 percent and pass the profile's available readback checks before normal control |
| Temperature rise | Apply the higher CPU or disk request immediately |
| Temperature fall | Wait for hysteresis and stability, write the lower duty, wait for the profile settle time, then check RPM and controller state again |
| Sensor, disk, RPM, command, write, or readback failure | Return to 100 percent and repeat startup checks |
| Stop | Apply 100 percent and pass the profile's available readback checks before exit |

Required disks must all return valid SMART temperatures. Required fan sensors
must all report at least `fan_min_rpm`. A command timeout terminates its whole
process group.

## ASRock Rack X570D4U-2L2T

The ASRock Rack profile follows the vendor's
[AST2500 protocol](https://download.asrock.com/Rack/TSD/FAQ/TSDQA-72.pdf).
The observations below apply to the tested board with BMC firmware 1.20.

| Item | Observed behavior |
|---|---|
| Manual mode write | Command `0x3a 0xd8` with sixteen `0x01` values succeeds |
| Duty write | Command `0x3a 0xd6` repeats the requested duty in all sixteen bytes |
| Duty readback | Command `0x3a 0xda` returns exactly sixteen bytes |
| Readback check | The first eight bytes must match the request. The final eight values report 30 percent on firmware 1.20 and are checked only for the range 0 to 100 |
| Mode readback | The independent getter returns completion code `0xcc` |
| Fan RPM | Six physical fan sensors are required |
| Lowest allowed duty | 50 percent |
| Command timeout | Exactly 10 seconds |
| Settle time after a decrease | 10 seconds |

The six physical fan headers in the
[board manual](https://download.asrock.com/Manual/X570D4U-2L2TBCM.pdf) are not
the same thing as the sixteen bytes in an IPMI command.

## Build and test

```sh
make clean && make
make check
./ipmifand -h
./ipmifand -V
./ipmifand -n -c conf/ipmifand.conf
```

`make check` tests all three profiles, v0.2 compatibility, command timeouts,
sensor and RPM failures, controller readback, configuration rejection, and the
systemd transaction. It rejects unit dependencies on networking, D-Bus,
devices, and other services. Dry run validates a configuration without running
`ipmitool` or `smartctl`.

## Install

```sh
sudo make install
sudoedit /etc/ipmifand/ipmifand.conf
sudo systemctl daemon-reload
sudo systemctl enable --now ipmifand.service
```

Review the installed configuration before enabling the service. An existing
configuration is kept and the new sample is written as `ipmifand.conf.new`.

| Installed path | Content |
|---|---|
| `$(PREFIX)/bin/ipmifand` | Daemon and cleanup helper |
| `$(UNITDIR)/ipmifand.service` | Service unit used by every profile |
| `$(SYSCONFDIR)/ipmifand/ipmifand.conf` | Configuration |

The service starts from `sysinit.target` and does not wait for networking,
D-Bus, `/dev/ipmi0`, or another service. The daemon loads `ipmi_si` and
`ipmi_devintf`, waits for `/dev/ipmi0`, and checks the BMC itself. If local IPMI
is not ready, the process exits and systemd retries it.

| Unit property | Value |
|---|---|
| `DefaultDependencies` | `no` |
| `Before` | `sysinit.target shutdown.target` |
| `WantedBy` | `sysinit.target` |
| `Restart` | `on-failure` |
| `TimeoutStopSec` | 120 seconds |
| Network, D-Bus, device, and service dependencies | None |

systemd still places the process in `system.slice` and connects its journal
output. These are system infrastructure relationships.

Version 0.3.0 documented an administrator override file at
`/etc/systemd/system/ipmifand.service.d/early-start.conf`. The package does not
own that file. If it still matches the old example, remove it, run
`systemctl daemon-reload`, and enable the service again.

## Runtime requirements

| Requirement | Use |
|---|---|
| `ipmitool` | BMC sensors and fan commands |
| `smartmontools` | Disk temperatures |
| `/dev/ipmi0` and Linux local IPMI support | Local profiles included in the binary |
| Root | Local IPMI and raw disk access |

The local KCS device handles IPMI commands serially. Stop
`ipmifand.service` before running another local `ipmitool` command. Competing
commands can cause a timeout and return fan duty to 100 percent.

## Supermicro X10DRU-i+ configuration

The supplied configuration describes two CPU sensors, four disks, and eight
fans. Its lowest duty is 34 percent. The CPU curve reaches 100 percent at 65 C
and the disk curve reaches 100 percent at 48 C.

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

Disk temperatures come from `smartctl` because they are not available through
`/dev/ipmi0`.

## ASRock Rack X570D4U-2L2T configuration

The separate example at `conf/asrockrack_x570d4u-2l2t.conf` describes one CPU
sensor, five disks, and six fans.

```ini
[global]
profile               = asrockrack_x570d4u-2l2t
command_timeout       = 10
pwm_floor             = 50
expected_fans          = 6
fan_min_rpm            = 500
startup_valid_samples = 3

[cpu]
expected_readings = 1

[peri]
expected_disks = 5
devices = /dev/sda /dev/sdb /dev/sdc /dev/sdd /dev/nvme0n1
```

The CPU reading must have the BMC label `CPU Temp`. The profile does not use an
operating system CPU sensor.

## Command line

```text
-h, --help          show help
-c, --config PATH   configuration file
-n, --dry-run       validate and log one cycle without hardware access
-v, --verbose       verbose logging
-V, --version       print version and exit
    --check-config  validate configuration without hardware access
    --check-platform  verify profile against DMI without fan writes
    --service-cleanup RESULT  run profile cleanup for systemd
```

`--service-cleanup` reads the active profile marker after an abnormal service
exit. It runs only that profile's 100 percent action. The helper does not add
raw IPMI commands to command template profiles.

## Debian package

Tagged releases contain an amd64 Debian package built on Ubuntu 20.04. A new
installation does not enable or start the service. An upgrade keeps the current
enablement and may restart a running service. Package installation does not
reboot the host.

Version 0.4.1 requires `command_timeout = 10` for the ASRock Rack profile.
Change the value from 4 to 10 before upgrading from 0.4.0. The service gives
the main process 120 seconds to stop. `ExecStopPost` receives a separate 120
second limit when cleanup is needed.

Packagers can stage files without systemd calls.

```sh
make DESTDIR="$pkgdir" PREFIX=/usr SYSCONFDIR=/etc \
     UNITDIR=/lib/systemd/system install
```

## Included libraries

| Path | Library | License |
|---|---|---|
| `third_party/inih/` | benhoyt/inih | BSD-3-Clause |
| `third_party/argparse/` | cofyc/argparse | MIT |

Vendored files keep their upstream license text and headers.

## License

MIT. See `LICENSE`.
