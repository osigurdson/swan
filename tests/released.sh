#!/bin/sh
# A packaged release on a distribution as it comes, for the release workflow. Run it as
# root in a container that is thrown away, as it installs packages and adds a user:
#
#   docker run --rm --security-opt seccomp=unconfined -v "$PWD:/swan:ro" -v "$PWD/.build/release:/release:ro" \
#       debian:12 sh /swan/tests/released.sh
#
# A new user installs swan, gets what swan doctor asks for, and builds, looks at and
# watches apps. On Alpine, which has another C library, only that swan says so clearly.
# A container has the kernel of the computer it runs on, so this doesn't test older ones.
set -eu

fail() {
	echo "released: $1" >&2
	[ ! -f out ] || cat out >&2
	exit 1
}

# The part as the user.
if [ "${1:-}" = user ]; then
	cd "$HOME"
	export PATH="$HOME/.local/bin:$PATH"
	case $2 in
	install) # Without a compiler: that is for swan doctor, and not an error.
		sh /swan/install.sh >out 2>&1 || fail "install.sh failed"
		cat out
		grep -q 'something that building apps needs is missing' out || fail "no word about what is missing"
		if grep -q "doesn't fit" out; then fail "blames the library for a missing compiler"; fi
		swan doctor >doctor 2>&1 || :
		;;
	build)
		start=$(date +%s%N)
		sh /swan/install.sh >out 2>&1 || fail "install.sh failed"
		took=$((($(date +%s%N) - start) / 1000000))
		echo "installed in $took ms, with the archive on the same computer"
		if grep -q "missing\|doesn't fit" out; then fail "install.sh complains"; fi
		[ "$(ls .cache/swan/watch | grep -c '^host-')" = 2 ] || fail "the windows for --watch weren't linked"
		[ "$took" -lt 2000 ] || fail "that took too long"
		swan doctor >out 2>&1 || fail "swan doctor finds something"

		swan init hello >out 2>&1 || fail "swan init"
		cd hello
		swan build >out 2>&1 || fail "swan build"
		cat out
		if grep -q 'compiling\|setting up' out; then fail "swan build compiled more than the app"; fi
		swan agent shot hello >out 2>&1 || fail "swan agent shot"
		[ -s hello.png ] || fail "no picture"
		swan agent check hello --expect "label:Hello, Swan!" >out 2>&1 || fail "swan agent check"

		# In a window that nobody sees.
		XDG_RUNTIME_DIR=$(mktemp -d)
		export XDG_RUNTIME_DIR WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1
		sway -c /dev/null >sway.log 2>&1 &
		sway=$!
		for _ in $(seq 1 100); do
			set -- "$XDG_RUNTIME_DIR"/wayland-[0-9]
			[ ! -S "$1" ] || break
			sleep .1
		done
		[ -S "$1" ] || { cat sway.log; fail "sway didn't start"; }
		export WAYLAND_DISPLAY="${1##*/}"
		swan run hello --watch >out 2>&1 &
		watch=$!
		says() {
			for _ in $(seq 1 200); do
				! grep -q -e "$1" out || return 0
				sleep .1
			done
			fail "--watch didn't say: $1"
		}
		says '^watching'
		echo '/* saved */' >>hello.c
		says 'hot rebuilt'
		if grep -q 'the app exited\|the app crashed\|failed' out; then fail "--watch lost the app"; fi
		kill "$watch"
		wait "$watch" || :
		kill "$sway"
		echo "--watch: $(grep 'hot rebuilt' out)"

		# A folder that builds without the swan command.
		cd "$HOME"
		swan init --project --no-git own >out 2>&1 || fail "swan init --project"
		cd own
		mv "$HOME/.local/bin/swan" "$HOME/.local/bin/swan.away"
		[ "$(ls ./*.[cho] | xargs)" = "./main.c ./swan-icons.h ./swan.c ./swan.h" ] || fail "the files of a --project folder"
		start=$(date +%s%N)
		make >out 2>&1 || fail "make in a --project folder"
		echo "--project: make took $((($(date +%s%N) - start) / 1000000)) ms"
		SWAN_SHOT=own.png ./own >out 2>&1 || fail "the app of a --project folder"
		[ -s own.png ] || fail "no picture of the --project app"

		# The download for a build of one's own, with nothing but a plain command.
		cd "$HOME"
		tar -xzf "/releases/v$SWAN_VERSION/swan-$SWAN_VERSION-amalgamation.tar.gz"
		cd "swan-$SWAN_VERSION-amalgamation"
		cmp swan.c "$HOME/own/swan.c" || fail "the swan.c to download is another one"
		cp "$HOME/own/main.c" .
		cc -O2 -o app main.c swan.c -lwayland-client -lxkbcommon -lm >out 2>&1 || fail "swan.c with a plain command"
		SWAN_SHOT=app.png ./app >out 2>&1 || fail "the app with a plain swan.c"
		[ -s app.png ] || fail "no picture of the app with a plain swan.c"
		;;
	alpine)
		sh /swan/install.sh >out 2>&1 || fail "install.sh failed"
		cat out
		grep -q "doesn't fit this computer: it needs glibc .* or later, and this computer has another C library, such as musl" out ||
			fail "no clear word about the C library"
		grep -q 'git clone https://github.com/osigurdson/swan' out || fail "doesn't say how to compile swan"
		if grep -q 'undefined reference\|ld:' out; then fail "a bare linker error"; fi
		swan init hello >out 2>&1 || :
		cd hello
		if swan build >out 2>&1; then fail "built with a library that doesn't fit"; fi
		grep -q "doesn't fit this computer: it needs glibc" out || fail "swan build isn't clear"
		if grep -q 'undefined reference' out; then fail "a bare linker error from swan build"; fi
		;;
	esac
	exit
fi

[ "$(id -u)" = 0 ] || fail "run this in a container, as root"
. /etc/os-release
export SWAN_RELEASE_BASE=file:///releases
archive=$(ls /release/swan-*-linux-"$(uname -m)".tar.gz)
version=${archive##*/swan-}
export SWAN_VERSION="${version%-linux-*}"
mkdir -p "/releases/v$SWAN_VERSION"
cp /release/* "/releases/v$SWAN_VERSION/"

# What install.sh needs, and sway for --watch.
export DEBIAN_FRONTEND=noninteractive
case $ID in
ubuntu | debian)
	apt-get -qq update
	apt-get -qq install -y --no-install-recommends curl ca-certificates sway >/dev/null
	;;
fedora) dnf -qy install curl tar sway util-linux >/dev/null ;; # util-linux has su
arch) pacman -Syu --noconfirm --needed curl sway >/dev/null ;;
alpine) apk add -q curl gcc musl-dev pkgconf wayland-dev libxkbcommon-dev ;;
*) fail "don't know $ID" ;;
esac

if [ "$ID" = alpine ]; then
	adduser -D someone
else
	useradd -m someone
	# Some give sway a capability, and a container without it then refuses to start it. A
	# copy has none.
	cp "$(command -v sway)" /usr/local/bin/sway
fi
as_user() {
	# su starts afresh, so that nothing of root's is left.
	su someone -c "SWAN_VERSION=$SWAN_VERSION SWAN_RELEASE_BASE=$SWAN_RELEASE_BASE sh /swan/tests/released.sh user $1"
}
if [ "$ID" = alpine ]; then
	as_user alpine
else
	as_user install
	# Exactly what swan doctor says to run.
	command=$(sed -n 's/\x1b\[[0-9;]*m//g; s/^ *sudo \(.*\)/\1/p' /home/someone/doctor | head -n1)
	[ -n "$command" ] || { cat /home/someone/doctor; fail "swan doctor doesn't say what to install"; }
	echo "swan doctor says: $command"
	case $ID in
	arch) $command --noconfirm >/dev/null ;;
	*) $command -y >/dev/null ;;
	esac
	as_user build
fi
echo "released: $PRETTY_NAME ok"
