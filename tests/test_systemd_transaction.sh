#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>

set -eu

unit=${1:-systemd/ipmifand.service}
fixture=$(mktemp -d)
trap 'rm -rf "$fixture"' EXIT HUP INT TERM

fail()
{
    printf 'systemd transaction audit failed: %s\n' "$1" >&2
    exit 1
}

test -f "$unit" || fail "not a regular file: $unit"
command -v systemd-analyze >/dev/null 2>&1 || fail 'systemd-analyze not found'

cp "$unit" "$fixture/ipmifand.service"

cat > "$fixture/ipmifand-boot-audit.target" <<'EOF'
[Unit]
Description=ipmifand boot transaction audit
DefaultDependencies=no
Requires=network.target sysinit.target basic.target ipmifand-network-probe.service
EOF

cat > "$fixture/network.target" <<'EOF'
[Unit]
Description=Synthetic network target
DefaultDependencies=no
EOF

cat > "$fixture/sysinit.target" <<'EOF'
[Unit]
Description=Synthetic system initialization target
DefaultDependencies=no
Requires=ipmifand.service
After=ipmifand.service
EOF

cat > "$fixture/basic.target" <<'EOF'
[Unit]
Description=Synthetic basic target
DefaultDependencies=no
Requires=sysinit.target
After=sysinit.target
EOF

cat > "$fixture/ipmifand-network-probe.service" <<'EOF'
[Unit]
Description=Synthetic network manager
DefaultDependencies=no
Requires=basic.target
After=basic.target
Before=network.target

[Service]
Type=oneshot
ExecStart=/bin/true
EOF

unit_path="$fixture:/etc/systemd/system:/run/systemd/system"
unit_path="$unit_path:/usr/local/lib/systemd/system"
unit_path="$unit_path:/usr/lib/systemd/system:/lib/systemd/system"
if ! SYSTEMD_UNIT_PATH="$unit_path" systemd-analyze verify \
        "$fixture/ipmifand-boot-audit.target" > "$fixture/good.log" 2>&1; then
    sed -n '1,160p' "$fixture/good.log" >&2
    fail 'the dependency-free unit did not produce a valid transaction'
fi

sed '/^DefaultDependencies=no$/a After=network.target' "$unit" \
    > "$fixture/ipmifand.service"
if SYSTEMD_UNIT_PATH="$unit_path" systemd-analyze verify \
        "$fixture/ipmifand-boot-audit.target" > "$fixture/bad.log" 2>&1; then
    sed -n '1,160p' "$fixture/bad.log" >&2
    fail 'the known cyclic unit unexpectedly passed verification'
fi
if ! grep -Eqi 'cyclic|ordering cycle' "$fixture/bad.log"; then
    sed -n '1,160p' "$fixture/bad.log" >&2
    fail 'the known bad transaction failed without detecting a cycle'
fi

printf 'systemd transaction audit: PASS (%s)\n' "$unit"
