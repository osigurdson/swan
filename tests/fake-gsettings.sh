# shellcheck shell=sh
# To be sourced by tests that run swan-themes, which changes the desktop's
# settings: from here on, gsettings is a stand-in that keeps them in
# $gsettings/values, one KEY='VALUE' on each line. A file called fail there makes
# it fail, and one called fail-set makes only its set fail.
#
#     . "$root/tests/fake-gsettings.sh"
#     fake_gsettings "$dir/gsettings"
fake_gsettings() {
	gsettings=$1
	mkdir -p "$gsettings/bin"
	cat >"$gsettings/bin/gsettings" <<-EOF
		#!/bin/sh
		PATH=/usr/bin:/bin
		cd '$gsettings' || exit 1
		echo "\$*" >>log
		[ ! -e fail ] && [ "\$2" = org.gnome.desktop.interface ] || exit 1
		case \$1 in
		get) sed -n "s/^\$3=//p" values | grep . ;;
		set)
			[ ! -e fail-set ] || exit 1
			grep -v "^\$3=" values >new
			echo "\$3='\$4'" >>new
			mv new values
			;;
		*) exit 1 ;;
		esac
	EOF
	chmod +x "$gsettings/bin/gsettings"
	printf "%s\n" "color-scheme='default'" "gtk-theme='Adwaita'" >"$gsettings/values"
	PATH=$gsettings/bin:$PATH
	# Were the real one ever run, it would only change a copy in its memory.
	GSETTINGS_BACKEND=memory DBUS_SESSION_BUS_ADDRESS=disabled:
	export PATH GSETTINGS_BACKEND DBUS_SESSION_BUS_ADDRESS
	if [ "$(command -v gsettings)" != "$gsettings/bin/gsettings" ]; then
		echo "the stand-in for gsettings isn't the one found" >&2
		exit 1
	fi
}
