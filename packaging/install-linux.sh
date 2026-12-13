#!/usr/bin/env bash
# Flight Deck for Linux: installs the Windows build of the game and runs it with Proton (or Wine).
#
#   bash install-linux.sh                install the latest release (or update it), add a launcher and a menu entry
#   flight-deck [game arguments]         start the game: updates it first when a new release is out
#                                        (game arguments as in PLAYING.txt, e.g. flight-deck --mission launch)
#   flight-deck --update                 update now, without starting the game
#   flight-deck --uninstall              remove the game, its launcher and its menu entry (saved settings stay)
#
# Where things go:  ~/.local/share/flight-deck/   game/ (FlightDeck.exe ...), prefix*/ (Proton/Wine prefixes),
#                                                  version, flight-deck.sh (this script)
#                   ~/.local/bin/flight-deck       the launcher
#                   ~/.local/share/applications/flight-deck.desktop
#
# Runner, first found:  umu-run (umu-launcher, fetches GE-Proton itself)  >  a Proton from Steam (GE-Proton or
# Valve's)  >  wine.  Choose one with FLIGHTDECK_RUNNER=umu|proton|wine; point at a Proton with
# FLIGHTDECK_PROTON=/path/to/proton-dir.   FLIGHTDECK_NO_UPDATE=1 skips the update check at start.
#
# Each update is checked against the release's SHA256SUMS before it replaces anything.
set -euo pipefail

REPO_URL=${FLIGHTDECK_REPO_URL:-https://github.com/LusciousLuchs/Project-F4U}
DATA=${XDG_DATA_HOME:-$HOME/.local/share}
HOME_DIR=${FLIGHTDECK_HOME:-$DATA/flight-deck}
BIN_DIR=${FLIGHTDECK_BIN:-$HOME/.local/bin}
APPS_DIR=$DATA/applications
SELF="$HOME_DIR/flight-deck.sh"

say() { printf '%s\n' "flight-deck: $*" >&2; }
die() { say "$*"; exit 1; }
need() { command -v "$1" >/dev/null 2>&1 || die "this needs '$1' (install it with your package manager)"; }

installed_version() { cat "$HOME_DIR/version" 2>/dev/null || true; }

# The newest release's version, from where GitHub's "latest" page redirects to (no API rate limit).
latest_version() {
    local url
    url=$(curl -fsL --max-time "${1:-20}" -o /dev/null -w '%{url_effective}' "$REPO_URL/releases/latest") || return 1
    url=${url##*/tag/}
    [[ $url =~ ^v?[0-9]+(\.[0-9]+)*$ ]] || return 1
    printf '%s\n' "${url#v}"
}

# version_gt A B: true when A is newer than B
version_gt() {
    [ "$1" != "$2" ] && [ "$(printf '%s\n%s\n' "$1" "$2" | sort -V | tail -n1)" = "$1" ]
}

# Download release $1, check it against SHA256SUMS, and put it in place. Returns non-zero (changing nothing)
# on any failure, so a failed update still leaves the installed game to play.
install_release() {
    local v=$1 tmp base zip rc=0
    need curl; need unzip; need sha256sum
    base="$REPO_URL/releases/download/v$v"
    zip="FlightDeck-$v-win64.zip"
    mkdir -p "$HOME_DIR"
    rm -rf "$HOME_DIR"/.download.*
    tmp=$(mktemp -d "$HOME_DIR/.download.XXXXXX") || return 1
    say "downloading Flight Deck $v"
    _fetch_and_swap "$v" "$tmp" "$base" "$zip" || rc=$?
    rm -rf "$tmp"
    return $rc
}

_fetch_and_swap() {
    local v=$1 tmp=$2 base=$3 zip=$4
    curl -fSL --progress-bar -o "$tmp/$zip" "$base/$zip" || { say "download failed"; return 1; }
    curl -fsSL -o "$tmp/SHA256SUMS" "$base/SHA256SUMS" || { say "could not get SHA256SUMS"; return 1; }
    curl -fsSL -o "$tmp/install-linux.sh" "$base/install-linux.sh" || rm -f "$tmp/install-linux.sh"
    (cd "$tmp" && grep -E "^[0-9a-f]{64} [ *]$zip\$" SHA256SUMS | sha256sum -c --status) \
        || { say "the download does not match SHA256SUMS; nothing was changed"; return 1; }
    unzip -q "$tmp/$zip" -d "$tmp/unpacked" || { say "could not unpack $zip"; return 1; }
    [ -f "$tmp/unpacked/FlightDeck/FlightDeck.exe" ] || { say "unexpected archive layout; nothing was changed"; return 1; }
    # swap the game folder in one step, so a failed update never leaves half a game
    rm -rf "$HOME_DIR/game.old"
    if [ -d "$HOME_DIR/game" ]; then mv "$HOME_DIR/game" "$HOME_DIR/game.old" || return 1; fi
    mv "$tmp/unpacked/FlightDeck" "$HOME_DIR/game" || { mv "$HOME_DIR/game.old" "$HOME_DIR/game"; return 1; }
    rm -rf "$HOME_DIR/game.old"
    printf '%s\n' "$v" > "$HOME_DIR/version"
    # the launcher script updates itself too, when the release's copy checks out
    if [ -s "$tmp/install-linux.sh" ] && (cd "$tmp" && grep -E '^[0-9a-f]{64} [ *]install-linux\.sh$' SHA256SUMS | sha256sum -c --status); then
        install -m 755 "$tmp/install-linux.sh" "$SELF.new" && mv "$SELF.new" "$SELF"
    fi
    say "Flight Deck $v is installed"
}

find_proton() {
    local d
    if [ -n "${FLIGHTDECK_PROTON:-}" ]; then printf '%s\n' "$FLIGHTDECK_PROTON"; return 0; fi
    for d in "$HOME/.steam/root/compatibilitytools.d" "$HOME/.local/share/Steam/compatibilitytools.d" \
             "$HOME/.var/app/com.valvesoftware.Steam/data/Steam/compatibilitytools.d"; do
        ls -d "$d"/GE-Proton* 2>/dev/null | sort -V | tail -n1 && return 0
    done
    for d in "$HOME/.steam/root/steamapps/common" "$HOME/.local/share/Steam/steamapps/common" \
             "$HOME/.var/app/com.valvesoftware.Steam/data/Steam/steamapps/common"; do
        ls -d "$d"/Proton* 2>/dev/null | grep -v -i 'easyanticheat\|battleye' | sort -V | tail -n1 && return 0
    done
    return 1
}

steam_root() {
    local d
    for d in "$HOME/.steam/root" "$HOME/.local/share/Steam" "$HOME/.var/app/com.valvesoftware.Steam/data/Steam"; do
        [ -d "$d" ] && { printf '%s\n' "$d"; return; }
    done
    printf '%s\n' "$HOME_DIR/steam"
}

run_game() {
    local exe="$HOME_DIR/game/FlightDeck.exe" runner=${FLIGHTDECK_RUNNER:-} proton
    [ -f "$exe" ] || die "Flight Deck is not installed; run: bash install-linux.sh"
    mkdir -p "$HOME_DIR/prefix"
    if [ -z "$runner" ]; then
        if command -v umu-run >/dev/null 2>&1; then runner=umu
        elif find_proton >/dev/null; then runner=proton
        elif command -v wine >/dev/null 2>&1; then runner=wine
        else die "no way to run Windows games found: install umu-launcher, Steam with Proton, or Wine"; fi
    fi
    cd "$HOME_DIR/game"
    # Game arguments go after Godot's "--"; engine arguments (--rendering-driver vulkan) may come before one.
    # The game leaves updating to this script: its banner says an update installs at the next start.
    local args=() a seen=0
    for a in "$@"; do [ "$a" = -- ] && seen=1; done
    if [ $seen = 1 ]; then args=("$@" --updates-managed-by-launcher)
    else args=(-- --updates-managed-by-launcher "$@"); fi
    case $runner in
        umu)
            mkdir -p "$HOME_DIR/prefix-umu"
            WINEPREFIX="$HOME_DIR/prefix-umu" GAMEID=${GAMEID:-0} PROTONPATH=${PROTONPATH:-GE-Proton} \
                exec umu-run "$exe" "${args[@]}" ;;
        proton)
            proton=$(find_proton) || die "no Proton found (set FLIGHTDECK_PROTON=/path/to/proton-dir)"
            mkdir -p "$(steam_root)"
            STEAM_COMPAT_DATA_PATH="$HOME_DIR/prefix" STEAM_COMPAT_CLIENT_INSTALL_PATH="$(steam_root)" \
                exec "$proton/proton" waitforexitandrun "$exe" "${args[@]}" ;;
        wine)
            mkdir -p "$HOME_DIR/prefix-wine"
            WINEPREFIX="$HOME_DIR/prefix-wine" WINEDEBUG=${WINEDEBUG:--all} exec wine "$exe" "${args[@]}" ;;
        *) die "unknown FLIGHTDECK_RUNNER '$runner' (umu, proton or wine)" ;;
    esac
}

update() {   # $1 = quiet: say nothing when offline or up to date
    local latest cur
    cur=$(installed_version)
    if ! latest=$(latest_version "${2:-20}"); then
        [ "${1:-}" = quiet ] || say "could not reach $REPO_URL to check for updates"
        return 0
    fi
    if [ -z "$cur" ] || version_gt "$latest" "$cur"; then
        install_release "$latest" || say "the update failed; the installed version is unchanged"
    elif [ "${1:-}" != quiet ]; then
        say "Flight Deck $cur is the latest version"
    fi
}

add_launchers() {
    mkdir -p "$BIN_DIR" "$APPS_DIR"
    cat > "$BIN_DIR/flight-deck" <<EOF
#!/usr/bin/env bash
exec bash "$SELF" "\$@"
EOF
    chmod 755 "$BIN_DIR/flight-deck"
    cat > "$APPS_DIR/flight-deck.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Flight Deck
Comment=WW2 Pacific carrier flight sim
Exec=$BIN_DIR/flight-deck
Icon=$HOME_DIR/game/FlightDeck.png
Terminal=false
Categories=Game;Simulation;
EOF
    command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q "$APPS_DIR" 2>/dev/null || true
}

uninstall() {
    rm -rf "$HOME_DIR"
    rm -f "$BIN_DIR/flight-deck" "$APPS_DIR/flight-deck.desktop"
    say "Flight Deck is uninstalled"
}

do_install() {
    need curl
    mkdir -p "$HOME_DIR"
    # keep a copy of this script as the launcher's engine (unless we are that copy already)
    if [ -f "${BASH_SOURCE[0]:-}" ] && [ "$(readlink -f "${BASH_SOURCE[0]}")" != "$(readlink -f "$SELF")" ]; then
        install -m 755 "${BASH_SOURCE[0]}" "$SELF"
    elif [ ! -f "$SELF" ]; then
        # piped into bash: fetch the release's copy
        local v; v=$(latest_version) || die "could not reach $REPO_URL"
        curl -fsSL -o "$SELF" "$REPO_URL/releases/download/v$v/install-linux.sh" && chmod 755 "$SELF"
    fi
    update
    add_launchers
    say "start it from your applications menu, or run: flight-deck"
    case ":$PATH:" in *":$BIN_DIR:"*) ;; *) say "($BIN_DIR is not on your PATH: run $BIN_DIR/flight-deck)";; esac
    if ! command -v umu-run >/dev/null 2>&1 && ! find_proton >/dev/null && ! command -v wine >/dev/null 2>&1; then
        say "to play, install one of: umu-launcher (recommended), Steam with Proton, or Wine"
    fi
}

# Installed copy started by the launcher: update, then play. Otherwise: install.
if [ "$(readlink -f "${BASH_SOURCE[0]:-/dev/null}")" = "$(readlink -f "$SELF" 2>/dev/null || echo none)" ]; then
    case ${1:-} in
        --update) update; exit 0 ;;
        --uninstall) uninstall; exit 0 ;;
        --version) installed_version; exit 0 ;;
    esac
    [ -n "${FLIGHTDECK_NO_UPDATE:-}" ] || update quiet 8
    run_game "$@"
else
    case ${1:-} in
        --uninstall) uninstall ;;
        *) do_install ;;
    esac
fi
