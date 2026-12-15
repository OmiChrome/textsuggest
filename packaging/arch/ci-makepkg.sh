#!/usr/bin/env bash
# Builds the pacman package from this checkout in an Arch container (as root), the way
# a user's makepkg would, then installs it and checks that the installed app runs.
# Usage: packaging/arch/ci-makepkg.sh [version]    Output: dist/*.pkg.tar.zst
set -euo pipefail
cd "$(dirname "$0")/../.."
root=$PWD
version=${1:-}

pacman -S --noconfirm --needed base-devel cmake qt6-base qt6-wayland wl-clipboard ydotool
if [ -n "$version" ]; then
    sed -i "s/^pkgver=.*/pkgver=${version}/" packaging/arch/PKGBUILD
fi

# makepkg refuses to run as root.
id builder >/dev/null 2>&1 || useradd -m builder
chown -R builder "$root"
su builder -c "cd '$root/packaging/arch' && makepkg -f --noconfirm"

# Take the app package only, never a textsuggest-debug one, whatever makepkg.conf says.
built=$(ls packaging/arch/textsuggest-[0-9]*-*.pkg.tar.zst)
[ "$(printf '%s\n' "$built" | wc -l)" = 1 ] || { echo "expected one package, got: $built"; exit 1; }
mkdir -p dist
cp "$built" dist/
pkg="dist/$(basename "$built")"
echo "Built $pkg"

# Install it like a user would and try it.
pacman -U --noconfirm "$pkg"
textsuggest --version
result=$(textsuggest --stdout --word "= 6*7")
[ "$result" = "42" ] || { echo "smoke test: expected 42, got '$result'"; exit 1; }
test -f /usr/lib/udev/rules.d/70-textsuggest-uinput.rules
grep -q '^X-KDE-Shortcuts=Meta+Shift+Space' /usr/share/applications/textsuggest.desktop
echo "Installed package works."
