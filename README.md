# ipmifand

A small C daemon that drives Supermicro IPMI fan zones from CPU
temperature (`ipmitool sensor`) and disk temperature (`smartctl`).
Single binary, INI-configured, shipped as a systemd service.

## Features

- Two independent fan zones (`cpu`, `peri`) with separate update
  intervals, PWM bounds, and temperature curves.
- Disk temperature via `smartctl` directly (no `hddtemp` dependency,
  works for SATA / SAS / NVMe via the same path).
- Linear-interpolated temperature -> PWM curves defined in INI.
- Restores BIOS automatic fan control on graceful exit so the
  hardware does not sit at the last manual PWM after the daemon
  stops.
- Zero compile-time dependencies beyond libc.

## Build

```sh
make
```

Build flags honor `CC`, `CFLAGS`, `LDFLAGS`, `PREFIX`, `SYSCONFDIR`,
`UNITDIR`, `DESTDIR`. Default `PREFIX=/usr/local`.

## Install

```sh
sudo make install
sudo systemctl daemon-reload
sudo systemctl enable --now ipmifand
```

Files installed:

| Path                                               | Source                  |
|----------------------------------------------------|-------------------------|
| `$(PREFIX)/bin/ipmifand`                           | `ipmifand`              |
| `$(PREFIX)/lib/systemd/system/ipmifand.service`    | `systemd/...service.in` |
| `$(SYSCONFDIR)/ipmifand/ipmifand.conf`             | `conf/ipmifand.conf` (only on first install; otherwise `.conf.new`) |

Existing config is never overwritten; a new sample lands beside it
as `ipmifand.conf.new` for you to diff and merge.

## Runtime Dependencies

- `ipmitool` (`net-analyzer/ipmitool` on Gentoo, `ipmitool` on
  Debian/Arch)
- `smartmontools` for `smartctl` (only required if any zone uses
  `source = disk`)
- Linux with `/sys/block/` (any modern kernel)

The daemon must run as root because `ipmitool` needs `/dev/ipmi0`
and `smartctl` needs raw block-device access.

## Configuration

Default location: `/etc/ipmifand/ipmifand.conf`. Override with
`ipmifand -c /path/to/file`.

```ini
[global]
tick = 1
restore_cmd     = ipmitool raw 0x30 0x45 0x01 0x00
restore_on_exit = 1

[cpu]
interval   = 3
pwm_min    = 8
pwm_max    = 255
source     = cmd
sensor_cmd = ipmitool sensor | grep CPU | grep -Po 'Temp\s+\|\s+[0-9]+' | grep -Po '[0-9]+'
fan_cmd    = ipmitool raw 0x30 0x70 0x66 0x01 0x00 0x%02x
curve      = 0:8 40:8 45:20 60:70 65:255 70:255

[peri]
interval = 10
pwm_min  = 8
pwm_max  = 255
source   = disk
fan_cmd  = ipmitool raw 0x30 0x70 0x66 0x01 0x01 0x%02x
curve    = 0:8 40:8 45:30 50:70 60:255 70:255
```

### Curve format

Whitespace-separated `temp:pwm` pairs, ascending in `temp`. Below
the first point the PWM is held flat; above the last point likewise.
Between points the daemon linearly interpolates and clamps to
`[pwm_min, pwm_max]`.

```
0:8 40:8 45:20 60:70 65:255 70:255
```

### `source = cmd` vs `source = disk`

- `cmd`: run `sensor_cmd` and take the maximum integer found across
  all output lines. Suitable for reading IPMI sensor output.
- `disk`: enumerate physical disks under `/sys/block` (`sd*`, `hd*`,
  `nvme*n*`) and parse `smartctl -A` output. Reports the maximum
  temperature across all disks.

### `restore_cmd`

Run on graceful shutdown (`SIGINT`/`SIGTERM`/`SIGHUP`). On Supermicro
X10/X11 boards the default `0x30 0x45 0x01 0x00` returns the BMC to
"Normal" mode (BIOS-driven thermal management). Replace with the
equivalent for your board if you are not on Supermicro, or set
`restore_on_exit = 0` to leave fans at the last manual PWM.

## CLI

```
ipmifand [options]

  -h, --help          show help
  -c, --config PATH   configuration file
  -n, --dry-run       log commands without executing them
  -v, --verbose       verbose logging
  -V, --version       print version and exit
```

## Hardware compatibility

Tested on Supermicro X10 / X11. The Supermicro raw command frames
(`raw 0x30 0x70 0x66 ...` for PWM, `raw 0x30 0x45 ...` for mode) do
not work on non-Supermicro boards. The framework itself is generic:
override `fan_cmd` and `restore_cmd` in `ipmifand.conf` for other
vendors. If you build a vendor profile that works, please send a PR
adding it to `conf/`.

## Third-party libraries

| Path                       | Library            | License      |
|----------------------------|--------------------|--------------|
| `third_party/inih/`        | benhoyt/inih       | BSD-3-Clause |
| `third_party/argparse/`    | cofyc/argparse     | MIT          |

Vendored verbatim. Upstream license texts kept beside each source.

## License

MIT. See `LICENSE`.
