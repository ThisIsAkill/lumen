#!/bin/bash
# Installs what Lumen needs, builds it, installs it to ~/.local and starts it
# with every Plasma login.
#
#   ./install.sh                  install or update (asks for sudo to add packages)
#   ./install.sh --no-recommended skip the recommended tools (fd, OCR, LibreOffice, ...)
#   ./install.sh --no-packages    don't touch system packages; only build and install
#   ./install.sh --uninstall      remove Lumen again
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
PREFIX="$HOME/.local"
UNIT_DIR="$HOME/.config/systemd/user"
UNIT_NAME=io.github.lumen.service
UNIT="$UNIT_DIR/$UNIT_NAME"
# Older versions used the generic name lumen.service, which other projects
# also use. Only ever touch that file when it is Lumen's own.
OLD_UNIT="$UNIT_DIR/lumen.service"
remove_old_unit() {
    if [ -f "$OLD_UNIT" ] && grep -qx 'Description=Lumen launcher (Meta+Space)' "$OLD_UNIT"; then
        systemctl --user disable --now lumen.service 2>/dev/null || true
        rm -f "$OLD_UNIT"
    fi
}
QUICKLOOK_DIR="${QUICKLOOK_DIR:-$(dirname "$HERE")/linux-quicklook}"
QUICKLOOK_REPO="https://github.com/ThisIsAkill/linux-quicklook.git"

WANT_PACKAGES=1
WANT_RECOMMENDED=1
for arg in "$@"; do
    case "$arg" in
        --uninstall)
            systemctl --user disable --now "$UNIT_NAME" 2>/dev/null || true
            remove_old_unit
            rm -f "$UNIT" "$PREFIX/bin/lumen" "$PREFIX/share/applications/io.github.lumen.desktop"
            systemctl --user daemon-reload
            echo "Lumen removed. Your snippets, quick links and clipboard history are kept in"
            echo "~/.config/lumen and ~/.local/share/lumen; delete those folders to remove them too."
            exit 0
            ;;
        --no-packages) WANT_PACKAGES=0 ;;
        --no-recommended) WANT_RECOMMENDED=0 ;;
        -h|--help) sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "Unknown option: $arg (see --help)" >&2; exit 1 ;;
    esac
done

if [ "$(id -u)" -eq 0 ]; then
    echo "Run this as your own user, not with sudo; it asks for sudo when it needs it." >&2
    exit 1
fi

# ---------------------------------------------------------------- packages
# Build dependencies (Lumen and the Quick Look previewer) and recommended
# runtime tools, per distribution. Recommended tools are "command:package":
# the package is skipped when the command already exists, so an installed
# alternative (libreoffice-still, pulseaudio, ...) is never replaced.

detect_distro() {
    local ids=""
    if [ -r /etc/os-release ]; then
        ids=$(. /etc/os-release; echo "${ID:-} ${ID_LIKE:-}")
    fi
    for id in $ids; do
        case "$id" in
            arch|manjaro|endeavouros|cachyos|garuda) echo arch; return ;;
            debian|ubuntu|neon|pop|linuxmint) echo debian; return ;;
            fedora|rhel|centos) echo fedora; return ;;
            opensuse*|suse|sles) echo suse; return ;;
        esac
    done
    command -v pacman >/dev/null && { echo arch; return; }
    command -v apt-get >/dev/null && { echo debian; return; }
    command -v dnf >/dev/null && { echo fedora; return; }
    command -v zypper >/dev/null && { echo suse; return; }
    echo unknown
}

DISTRO=$(detect_distro)
# Image-based systems (Fedora Atomic, openSUSE Aeon/Kalpa/MicroOS, SteamOS)
# can't install build dependencies into the running system.
IMMUTABLE=0
OS_ID=$( [ -r /etc/os-release ] && . /etc/os-release; echo "${ID:-}")
if [ -e /run/ostree-booted ]; then
    IMMUTABLE=1
else
    case "$OS_ID" in steamos|opensuse-microos|opensuse-aeon|opensuse-kalpa) IMMUTABLE=1 ;; esac
fi
case "$DISTRO" in
    arch)
        BUILD_PKGS="base-devel cmake ninja git pkgconf extra-cmake-modules
            qt6-base qt6-wayland qt6-multimedia qt6-declarative qt6-shadertools layer-shell-qt
            kio krunner kglobalaccel kxmlgui kconfig solid syntax-highlighting kservice
            libx11 libxtst zxing-cpp poppler-qt6 libarchive at-spi2-core glib2
            libevdev libxkbcommon"
        RECOMMENDED="fd:fd wl-copy:wl-clipboard plocate:plocate soffice:libreoffice-fresh
            spectacle:spectacle tesseract:tesseract -:tesseract-data-eng
            wpctl:wireplumber pactl:pipewire-pulse bluetoothctl:bluez-utils nmcli:networkmanager
            checkupdates:pacman-contrib flatpak:flatpak"
        ;;
    debian)
        BUILD_PKGS="build-essential cmake ninja-build git pkg-config extra-cmake-modules
            qt6-base-dev qt6-base-private-dev libqt6sql6-sqlite qt6-wayland-dev qt6-wayland-dev-tools
            qt6-multimedia-dev liblayershellqtinterface-dev qt6-declarative-dev qt6-shader-baker libqt6shadertools6-dev
            libkf6kio-dev libkf6runner-dev libkf6globalaccel-dev libkf6xmlgui-dev libkf6config-dev
            libkf6solid-dev libkf6syntaxhighlighting-dev libkf6service-dev
            libx11-dev libxtst-dev libzxing-dev libpoppler-qt6-dev libarchive-dev
            libatspi2.0-dev libglib2.0-dev libevdev-dev libxkbcommon-dev"
        RECOMMENDED="fdfind:fd-find wl-copy:wl-clipboard plocate:plocate soffice:libreoffice
            spectacle:kde-spectacle tesseract:tesseract-ocr -:tesseract-ocr-eng
            wpctl:wireplumber pactl:pipewire-pulse bluetoothctl:bluez nmcli:network-manager flatpak:flatpak"
        ;;
    fedora)
        BUILD_PKGS="gcc-c++ cmake ninja-build git pkgconf-pkg-config extra-cmake-modules
            qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtwayland-devel qt6-qtmultimedia-devel
            layer-shell-qt-devel qt6-qtdeclarative-devel qt6-qtshadertools-devel
            kf6-kio-devel kf6-krunner-devel kf6-kglobalaccel-devel kf6-kxmlgui-devel kf6-kconfig-devel
            kf6-solid-devel kf6-syntax-highlighting-devel kf6-kservice-devel
            libX11-devel libXtst-devel zxing-cpp-devel poppler-qt6-devel libarchive-devel
            at-spi2-core-devel glib2-devel libevdev-devel libxkbcommon-devel"
        RECOMMENDED="fd:fd-find wl-copy:wl-clipboard plocate:plocate soffice:libreoffice
            spectacle:spectacle tesseract:tesseract -:tesseract-langpack-eng
            wpctl:wireplumber pactl:pipewire-pulseaudio bluetoothctl:bluez nmcli:NetworkManager flatpak:flatpak"
        ;;
    suse)
        BUILD_PKGS="gcc-c++ cmake ninja git pkgconf kf6-extra-cmake-modules
            qt6-base-devel qt6-base-private-devel qt6-sql-sqlite qt6-wayland-devel qt6-multimedia-devel
            layer-shell-qt6-devel qt6-declarative-devel qt6-shadertools-devel
            kf6-kio-devel kf6-krunner-devel kf6-kglobalaccel-devel kf6-kxmlgui-devel kf6-kconfig-devel
            kf6-solid-devel kf6-syntax-highlighting-devel kf6-kservice-devel
            libX11-devel libXtst-devel zxing-cpp-devel libpoppler-qt6-devel libarchive-devel
            at-spi2-core-devel glib2-devel libevdev-devel libxkbcommon-devel"
        RECOMMENDED="fd:fd wl-copy:wl-clipboard plocate:plocate soffice:libreoffice
            spectacle:spectacle tesseract:tesseract-ocr -:tesseract-ocr-traineddata-english
            wpctl:wireplumber pactl:pipewire-pulseaudio bluetoothctl:bluez nmcli:NetworkManager flatpak:flatpak"
        ;;
esac

# pkg_install PACKAGE...: installs them, skipping ones already installed.
pkg_install() {
    case "$DISTRO" in
        arch) sudo pacman -S --needed --noconfirm "$@" ;;
        debian) sudo DEBIAN_FRONTEND=noninteractive apt-get install -y "$@" ;;
        fedora) sudo dnf install -y "$@" ;;
        suse) sudo zypper --non-interactive install --no-recommends "$@" ;;
    esac
}

pkg_refresh() {
    case "$DISTRO" in
        debian) sudo apt-get update ;;
        *) : ;;  # dnf and zypper refresh on their own; pacman -Sy alone would be a partial upgrade
    esac
}

# install_list PACKAGE...: installs all at once; if that fails (a name this
# release doesn't have, a conflict), installs them one by one and prints the
# ones that still fail. Sets FAILED.
install_list() {
    FAILED=""
    pkg_install "$@" && return 0
    echo "    Installing one by one to find the package that failed..."
    for p in "$@"; do
        pkg_install "$p" >/dev/null 2>&1 || FAILED="$FAILED $p"
    done
    [ -z "$FAILED" ]
}

if [ "$WANT_PACKAGES" = 1 ]; then
    if [ "$IMMUTABLE" = 1 ]; then
        echo "Note: this is an image-based system ($OS_ID), so no packages are installed"
        echo "into it. Build Lumen in a toolbox or distrobox with the packages listed"
        echo "under Install in README.md, or layer them (e.g. rpm-ostree install ...)."
    elif [ "$DISTRO" = unknown ]; then
        echo "Note: unknown distribution, so no packages are installed. Install the"
        echo "packages listed under Install in README.md, then run this again."
    elif ! command -v sudo >/dev/null; then
        echo "Note: sudo is not installed, so no packages are installed. Install the"
        echo "packages listed under Install in README.md as root, then run this again."
    else
        echo "==> Installing build dependencies ($DISTRO; sudo may ask for your password)"
        pkg_refresh || true
        install_list $BUILD_PKGS || true
        if [ -n "${FAILED:-}" ]; then
            echo "    Could not install:$FAILED"
            [ "$DISTRO" = arch ] && echo "    (If downloads failed, update first: sudo pacman -Syu)"
            echo "    The build below says which of them it really needs."
        fi

        if [ "$WANT_RECOMMENDED" = 1 ]; then
            echo "==> Installing recommended tools"
            todo=""
            for entry in $RECOMMENDED; do
                cmd=${entry%%:*}
                pkg=${entry#*:}
                if [ "$cmd" != - ] && command -v "$cmd" >/dev/null; then
                    continue
                fi
                todo="$todo $pkg"
            done
            if [ -n "$todo" ]; then
                install_list $todo || echo "    Skipped (not available here):$FAILED"
            else
                echo "    all present."
            fi
            # Install Packages searches Flathub; Debian and Ubuntu don't add it.
            if command -v flatpak >/dev/null && ! flatpak remotes --columns=name 2>/dev/null | grep -qx flathub; then
                sudo flatpak remote-add --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo || true
            fi
            # plocate needs its database before the first search.
            if command -v updatedb >/dev/null && [ ! -s /var/lib/plocate/plocate.db ]; then
                sudo updatedb || true
            fi
        fi
    fi
fi

command -v fd >/dev/null || command -v fdfind >/dev/null || echo "Note: 'fd' is not installed; see README.md for what it is used for."
for tool in wl-copy wl-paste plocate; do
    command -v "$tool" >/dev/null || echo "Note: '$tool' is not installed; see README.md for what it is used for."
done

# ---------------------------------------------------------------- quick look
if [ ! -f "$QUICKLOOK_DIR/CMakeLists.txt" ]; then
    echo "==> Fetching the Quick Look previewer into $QUICKLOOK_DIR"
    if ! command -v git >/dev/null; then
        echo "git is needed to fetch $QUICKLOOK_REPO; install git and run this again." >&2
        exit 1
    fi
    git clone --depth 1 "$QUICKLOOK_REPO" "$QUICKLOOK_DIR"
fi

# ---------------------------------------------------------------- build
for tool in cmake ninja; do
    if ! command -v "$tool" >/dev/null; then
        echo "'$tool' is missing and could not be installed; install it and run this again." >&2
        exit 1
    fi
done

echo "==> Building"
log="$HERE/build/configure.log"
mkdir -p "$HERE/build"
if ! cmake -S "$HERE" -B "$HERE/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" -DQUICKLOOK_DIR="$QUICKLOOK_DIR" >"$log" 2>&1; then
    grep -E "Could not find|not found|No package|CMake Error" "$log" | sort -u | head -20 >&2 || true
    echo >&2
    echo "Configuring failed; a library above is missing (full log: $log)." >&2
    echo "Install its development package and run ./install.sh again." >&2
    exit 1
fi
cmake --build "$HERE/build"
cmake --install "$HERE/build" >/dev/null

echo "==> Starting Lumen with your Plasma session"
mkdir -p "$UNIT_DIR"
remove_old_unit
cat > "$UNIT" <<EOF
[Unit]
Description=Lumen launcher (Meta+Space)
PartOf=graphical-session.target
After=graphical-session.target

[Service]
ExecStart=$PREFIX/bin/lumen
Restart=on-failure
RestartSec=2

[Install]
WantedBy=graphical-session.target
EOF
systemctl --user daemon-reload
systemctl --user enable "$UNIT_NAME" >/dev/null 2>&1
if [ -n "${WAYLAND_DISPLAY:-}${DISPLAY:-}" ]; then
    systemctl --user restart "$UNIT_NAME"
    echo "    running."
else
    echo "    enabled; it starts with your next Plasma login."
fi

cat <<EOF

Done. Press Meta+Space to open Lumen. To use another shortcut: type
"Lumen Settings" in Lumen, or System Settings → Keyboard → Shortcuts → Lumen.

Optional: to expand snippet keywords typed in any app (;addr), also run
  sudo $HERE/helper/install-helper.sh
EOF
