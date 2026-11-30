#!/usr/bin/env bash
set -euo pipefail

ROOT="${1:?usage: appimage_theme_test.sh <repository-root>}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

APPDIR="$TMP/appdir"
HOST="$TMP/host"
RESULT="$TMP/result"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/plugins" \
         "$HOST/plugins/platformthemes" "$HOST/plugins/styles" \
         "$TMP/home" "$TMP/data"

cp "$ROOT/packaging/appimage/AppRun" "$APPDIR/AppRun"
cat > "$APPDIR/usr/bin/corvus" <<'STUB'
#!/usr/bin/env bash
{
    printf 'QT_QPA_PLATFORMTHEME=%s\n' "${QT_QPA_PLATFORMTHEME:-}"
    printf 'QT_STYLE_OVERRIDE=%s\n' "${QT_STYLE_OVERRIDE:-}"
    printf 'QT_PLUGIN_PATH=%s\n' "${QT_PLUGIN_PATH:-}"
} > "$TEST_RESULT"
STUB
chmod +x "$APPDIR/AppRun" "$APPDIR/usr/bin/corvus"

printf 'test KDE platform plugin placeholder\\n' > "$HOST/plugins/platformthemes/KDEPlasmaPlatformTheme6.so"
printf 'test Breeze style plugin placeholder\\n' > "$HOST/plugins/styles/breeze6.so"

# Plasma: do not load host KDE plugins into the AppImage's bundled Qt process.
# Keep the bundled plugin roots isolated and use only the portal theme adapter.
env -u QT_QPA_PLATFORMTHEME -u QT_STYLE_OVERRIDE \
    APPIMAGE="$TMP/Corvus.AppImage" \
    HOME="$TMP/home" XDG_DATA_HOME="$TMP/data" \
    XDG_CURRENT_DESKTOP="KDE" KDE_SESSION_VERSION=6 \
    QT_PLUGIN_PATH="$HOST/plugins" TEST_RESULT="$RESULT" \
    "$APPDIR/AppRun"
grep -Fx 'QT_QPA_PLATFORMTHEME=xdgdesktopportal' "$RESULT"
grep -Fx 'QT_STYLE_OVERRIDE=' "$RESULT"
grep -Fx "QT_PLUGIN_PATH=$APPDIR/usr/plugins" "$RESULT"

# GNOME and other desktops get the same portal palette integration.
env -u QT_QPA_PLATFORMTHEME -u QT_STYLE_OVERRIDE \
    APPIMAGE="$TMP/Corvus.AppImage" \
    HOME="$TMP/home" XDG_DATA_HOME="$TMP/data" \
    XDG_CURRENT_DESKTOP="GNOME" \
    QT_PLUGIN_PATH="$HOST/plugins" TEST_RESULT="$RESULT" \
    "$APPDIR/AppRun"
grep -Fx 'QT_QPA_PLATFORMTHEME=xdgdesktopportal' "$RESULT"
grep -Fx 'QT_STYLE_OVERRIDE=' "$RESULT"
grep -Fx "QT_PLUGIN_PATH=$APPDIR/usr/plugins" "$RESULT"

# A KDE session's inherited "kde" QPA plugin name must not point at
# a plugin that is intentionally absent from the bundled Qt plugin path.
env QT_QPA_PLATFORMTHEME="kde" \
    APPIMAGE="$TMP/Corvus.AppImage" \
    HOME="$TMP/home" XDG_DATA_HOME="$TMP/data" \
    XDG_CURRENT_DESKTOP="KDE" KDE_SESSION_VERSION=6 \
    QT_PLUGIN_PATH="$HOST/plugins" TEST_RESULT="$RESULT" \
    "$APPDIR/AppRun"
grep -Fx 'QT_QPA_PLATFORMTHEME=xdgdesktopportal' "$RESULT"
grep -Fx "QT_PLUGIN_PATH=$APPDIR/usr/plugins" "$RESULT"

# Other explicit user choices always win.
env QT_QPA_PLATFORMTHEME="custom" QT_STYLE_OVERRIDE="Fusion" \
    APPIMAGE="$TMP/Corvus.AppImage" \
    HOME="$TMP/home" XDG_DATA_HOME="$TMP/data" \
    XDG_CURRENT_DESKTOP="KDE" KDE_SESSION_VERSION=6 \
    QT_PLUGIN_PATH="$HOST/plugins" TEST_RESULT="$RESULT" \
    "$APPDIR/AppRun"
grep -Fx 'QT_QPA_PLATFORMTHEME=custom' "$RESULT"
grep -Fx 'QT_STYLE_OVERRIDE=Fusion' "$RESULT"
grep -Fx "QT_PLUGIN_PATH=$APPDIR/usr/plugins" "$RESULT"

printf 'AppImage desktop style selection tests passed.\n'
