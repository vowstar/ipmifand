#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>

set -eu

unit=${1:-systemd/ipmifand.service}
expected_config=${2:-/etc/ipmifand/ipmifand.conf}
normalized=$(mktemp)
trap 'rm -f "$normalized"' EXIT HUP INT TERM

fail()
{
    printf 'systemd unit audit failed: %s\n' "$1" >&2
    exit 1
}

test -f "$unit" || fail "not a regular file: $unit"

awk '
function trim(value)
{
    sub(/^[[:space:]]+/, "", value)
    sub(/[[:space:]]+$/, "", value)
    return value
}

function reject(message)
{
    printf "systemd unit audit failed: %s at line %d\n", message, NR \
        > "/dev/stderr"
    failed = 1
    exit 1
}

function allowed(section, key)
{
    if (section == "Unit") {
        return key == "Description" || key == "Documentation" ||
            key == "DefaultDependencies" || key == "Before" ||
            key == "Conflicts" || key == "ConditionPathExists"
    }
    if (section == "Service") {
        return key == "Type" || key == "ExecStart" ||
            key == "ExecStopPost" || key == "Restart" ||
            key == "RestartSec" || key == "TimeoutStopSec" ||
            key == "KillSignal" || key == "NoNewPrivileges" ||
            key == "ProtectHome"
    }
    if (section == "Install") {
        return key == "WantedBy"
    }
    return 0
}

{
    raw = $0
    if (raw ~ /\\[[:space:]]*$/) {
        reject("continuation lines are forbidden")
    }

    line = trim(raw)
    if (line == "" || line ~ /^[#;]/) {
        next
    }

    if (line ~ /^\[[^]]+\]$/) {
        current = substr(line, 2, length(line) - 2)
        if (current != "Unit" && current != "Service" &&
            current != "Install") {
            reject("unknown section " current)
        }
        if (seen_section[current]++) {
            reject("duplicate section " current)
        }
        next
    }

    if (current == "") {
        reject("directive outside a section")
    }
    equals = index(line, "=")
    if (!equals) {
        reject("malformed directive")
    }
    key = trim(substr(line, 1, equals - 1))
    value = trim(substr(line, equals + 1))
    if (key !~ /^[A-Za-z][A-Za-z0-9]*$/) {
        reject("malformed directive name")
    }
    if (!allowed(current, key)) {
        reject("forbidden directive " key)
    }
    identity = current SUBSEP key
    if (seen[identity]++) {
        reject("duplicate directive " key)
    }
    printf "[%s] %s=%s\n", current, key, value
}

END {
    if (!failed && (!seen_section["Unit"] || !seen_section["Service"] ||
                    !seen_section["Install"])) {
        print "systemd unit audit failed: required section missing" \
            > "/dev/stderr"
        exit 1
    }
}
' "$unit" > "$normalized" || fail 'syntax or allowlist violation'

require_line()
{
    grep -Fqx "$1" "$normalized" || fail "missing or changed: $1"
}

require_line '[Unit] Description=Profile-driven IPMI fan daemon'
require_line '[Unit] Documentation=https://github.com/vowstar/ipmifand'
require_line '[Unit] DefaultDependencies=no'
require_line '[Unit] Before=sysinit.target shutdown.target'
require_line '[Unit] Conflicts=shutdown.target'
require_line "[Unit] ConditionPathExists=$expected_config"
require_line '[Service] Type=simple'
require_line '[Service] Restart=on-failure'
require_line '[Service] RestartSec=5s'
require_line '[Service] TimeoutStopSec=120s'
require_line '[Service] KillSignal=SIGTERM'
require_line '[Service] NoNewPrivileges=true'
require_line '[Service] ProtectHome=true'
require_line '[Install] WantedBy=sysinit.target'

exec_start=$(grep -F '[Service] ExecStart=' "$normalized")
case "$exec_start" in
    "[Service] ExecStart="*/ipmifand" -c $expected_config") ;;
    *) fail 'ExecStart must use the packaged daemon and config' ;;
esac
cleanup_pattern='^\[Service\] ExecStopPost=-/[^[:space:]]*/ipmifand '
cleanup_pattern="${cleanup_pattern}--service-cleanup "
cleanup_pattern="${cleanup_pattern}"'[$][{]SERVICE_RESULT[}]$'
grep -Eq "$cleanup_pattern" \
    "$normalized" || fail 'ExecStopPost must use fail-safe cleanup'

if test -e systemd/ipmifand-early-start.conf; then
    fail 'split early-start drop-in must not be reintroduced'
fi

printf 'systemd unit audit: PASS (%s)\n' "$unit"
