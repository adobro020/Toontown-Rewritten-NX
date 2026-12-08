# SPDX-License-Identifier: GPL-2.0-only
# shellcheck shell=bash
#
# Shared by tools/deploy.sh and tools/pull-logs.sh: where the console is, and
# the one directory on its SD card that this project may touch.
#
# The console's address is private to the person who owns it, and this
# repository is public: it is never written into a tracked file. It comes
# from the command line (IP=, PORT=), the environment, or the git-ignored
# tools/console.local (see tools/console.local.example), in that order.
#
# Transfers go to the console's FTP server: Sphaira's since 2026-12-05
# (OunceShell's before). OunceShell served the SD card at the FTP root;
# Sphaira shows each of the console's storages as a mount at its root
# (/sdmc:/ for the SD card, beside the system's own: /bis_system:/, ...).
# CONSOLE_SD_ROOT says which: empty, or exactly /sdmc:. Nothing else is
# accepted, so no transfer can reach another storage. Every remote path is
# built by remote_path(), which keeps it under the app's folder on the SD card
# (CLAUDE.md rule 6). The folder depends on the console (ADR 0032):
# SWITCH=1 is <SD card>/switch/Toontown-Rewritten-NX/, SWITCH=2 (the default)
# <SD card>/switch/Toontown-Rewritten-NX2/. Nothing else is accepted.

APP_FOLDER=Toontown-Rewritten-NX2
REMOTE_ROOT=/switch/$APP_FOLDER

console_die() {
    echo "$(basename "$0"): $*" >&2
    exit 1
}

# Reads KEY=value lines (no shell evaluation) from tools/console.local into
# the variables below, unless they are already set.
console_load() {
    local file="$1/tools/console.local" key value
    if [ -f "$file" ]; then
        while IFS='=' read -r key value; do
            case "$key" in
            '' | \#*) continue ;;
            CONSOLE_IP | CONSOLE_PORT | CONSOLE_SD_ROOT | SWITCH | FTP_USER | FTP_PASS | LOGSERVER_HOST | LOGSERVER_PORT) ;;
            *) console_die "tools/console.local: unknown key '$key'" ;;
            esac
            value=${value%$'\r'}
            value=${value#\"}
            value=${value%\"}
            if [ -z "${!key:-}" ]; then
                printf -v "$key" '%s' "$value"
            fi
        done <"$file"
    fi
    CONSOLE_PORT=${CONSOLE_PORT:-21}
    [ -n "${CONSOLE_IP:-}" ] ||
        console_die "no console address: pass IP=<address> (and PORT=<port>), or copy tools/console.local.example to tools/console.local"
    [[ $CONSOLE_IP =~ ^[0-9]{1,3}(\.[0-9]{1,3}){3}$ ]] ||
        console_die "IP must be an IPv4 address, got '$CONSOLE_IP'"
    if ! [[ $CONSOLE_PORT =~ ^[0-9]{1,5}$ ]] || [ "$CONSOLE_PORT" -lt 1 ] ||
        [ "$CONSOLE_PORT" -gt 65535 ]; then
        console_die "PORT must be 1-65535, got '$CONSOLE_PORT'"
    fi
    case "${SWITCH:-2}" in
    1) APP_FOLDER=Toontown-Rewritten-NX ;;
    2) APP_FOLDER=Toontown-Rewritten-NX2 ;;
    *) console_die "SWITCH must be 1 or 2, got '$SWITCH'" ;;
    esac
    case "${CONSOLE_SD_ROOT:-}" in
    '' | /sdmc:) REMOTE_ROOT=${CONSOLE_SD_ROOT:-}/switch/$APP_FOLDER ;;
    *) console_die "CONSOLE_SD_ROOT must be empty or /sdmc:, got '$CONSOLE_SD_ROOT'" ;;
    esac
}

# remote_path REL: REL under the app's folder, or exit. No "..", no absolute
# paths, only plain file-name characters.
remote_path() {
    local rel=$1
    [[ $rel =~ ^[A-Za-z0-9._-]+(/[A-Za-z0-9._-]+)*$ ]] || console_die "refusing remote path '$rel'"
    case "/$rel/" in
    */../* | */./*) console_die "refusing remote path '$rel'" ;;
    esac
    printf '%s/%s' "$REMOTE_ROOT" "$rel"
}

# lftp_run: runs the lftp commands on stdin against the console. The
# commands (and any FTP password) go through stdin, never the argument list,
# so they do not show in `ps`.
lftp_run() {
    local script
    script=$(
        cat <<EOF
set cmd:fail-exit yes
set net:timeout 10
set net:max-retries 2
set net:reconnect-interval-base 1
set net:reconnect-interval-max 1
set ftp:ssl-allow no
set ftp:passive-mode yes
set xfer:clobber yes
open -p $CONSOLE_PORT $CONSOLE_IP
EOF
        if [ -n "${FTP_USER:-}" ]; then
            printf 'user "%s" "%s"\n' "$FTP_USER" "${FTP_PASS:-}"
        fi
        cat
        echo bye
    )
    if ! lftp <<<"$script"; then
        echo "$(basename "$0"): the transfer with $CONSOLE_IP:$CONSOLE_PORT failed." >&2
        echo "  Most often the console is off or asleep, or Sphaira (its FTP server) is not open." >&2
        echo "  Open Sphaira with its FTP server on and run the command again; not retrying." >&2
        echo "  Without FTP, use the SD card reader (docs/hardware/README.md)." >&2
        return 1
    fi
}
