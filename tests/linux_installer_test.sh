#!/usr/bin/env bash
set -euo pipefail

installer=${1:?expected the Linux installer archive}
standalone=${2:?expected the standalone CLI archive}
version=${3:?expected the CLI version}
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
export HOME="$tmp/home" XDG_DATA_HOME="$tmp/data" XDG_CONFIG_HOME="$tmp/config" XDG_CACHE_HOME="$tmp/cache"
mkdir -p "$HOME/.local/bin" "$tmp/installer" "$tmp/standalone"
tar -xzf "$installer" -C "$tmp/installer"
tar -xzf "$standalone" -C "$tmp/standalone"

app="$HOME/.local/opt/corvus"
setup="$tmp/installer/install.sh"
cli="$tmp/standalone/corvus-cli"
test -s "$tmp/standalone/LICENSE.corvus-cli"
[[ "$("$cli" --version)" == "corvus-cli $version "* ]]
printf 'existing user command\n' > "$HOME/.local/bin/corvus-cli"

# An incomplete archive must fail before installing a partial application.
mv "$tmp/installer/corvus-cli" "$tmp/missing-cli"
if "$setup" >/dev/null 2>&1; then
    printf 'Installer accepted a missing backend.\n' >&2
    exit 1
fi
test ! -e "$app/corvus"
mv "$tmp/missing-cli" "$tmp/installer/corvus-cli"

"$setup"
test -x "$app/corvus"
test -x "$app/corvus-cli"
cmp "$cli" "$app/corvus-cli"
cmp "$tmp/standalone/LICENSE.corvus-cli" "$app/LICENSE.corvus-cli"
[[ "$("$app/corvus-cli" --version)" == "corvus-cli $version "* ]]
"$setup"
"$setup" --uninstall
test ! -e "$app/corvus-cli"
test ! -e "$app/.corvus-cli.sha256"
test ! -e "$app/LICENSE.corvus-cli"

# A replacement supplied after installation also belongs to the user.
"$setup"
cp "$HOME/.local/bin/corvus-cli" "$app/corvus-cli"
"$setup"
"$setup" --uninstall
cmp "$HOME/.local/bin/corvus-cli" "$app/corvus-cli"

# A manually installed program must survive both an upgrade and uninstall.
"$setup"
"$setup" --uninstall
grep -qx 'existing user command' "$HOME/.local/bin/corvus-cli"
cmp "$HOME/.local/bin/corvus-cli" "$app/corvus-cli"
printf 'Linux installer and standalone corvus-cli checks passed.\n'
