#!/bin/sh
# 为当前用户注册或卸载浏览器的 native messaging 清单，可以重复执行。
# 从已安装的 GacPass 里运行：install-native-host.sh [--uninstall]
set -eu

if [ "$(uname)" = Darwin ]; then
	config="$HOME/Library/Application Support"
	browser1="$config/Google/Chrome"
	browser2="$config/Microsoft Edge"
	bridge_dir=../MacOS
else
	config="${XDG_CONFIG_HOME:-$HOME/.config}"
	browser1="$config/google-chrome"
	browser2="$config/chromium"
	bridge_dir=../../bin
fi
name=com.unifs.gacpass

case "${1-}" in
"")
	cd "$(dirname "$0")"
	if [ ! -x "$bridge_dir/gacpass-bridge" ]; then
		echo "gacpass-bridge not found, run this script from the installed GacPass." >&2
		exit 1
	fi
	# 写进 JSON 前转义反斜杠和引号
	bridge=$(cd "$bridge_dir" && pwd -P | sed 's/[\\"]/\\&/g')/gacpass-bridge
	for browser in "$browser1" "$browser2"; do
		manifest="$browser/NativeMessagingHosts/$name.json"
		mkdir -p "$browser/NativeMessagingHosts"
		cat > "$manifest" <<JSON
{
  "name": "$name",
  "description": "GacPass",
  "path": "$bridge",
  "type": "stdio",
  "allowed_origins": [
    "chrome-extension://knldjmfmopnpolahpmmgbagdohdnhkik/",
    "chrome-extension://mfdmkganclmlmlhngflpehddekddgplf/",
    "chrome-extension://mbnpkddofokbngnmphndhjiajobmomih/"
  ]
}
JSON
		echo "Installed $manifest"
	done
	;;
--uninstall)
	for browser in "$browser1" "$browser2"; do
		manifest="$browser/NativeMessagingHosts/$name.json"
		rm -f "$manifest"
		echo "Removed $manifest"
	done
	;;
*)
	echo "Usage: $0 [--uninstall]" >&2
	exit 2
	;;
esac
