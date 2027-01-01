set -eu
dest=$(mktemp -d)
make -j"${JOBS:-1}" wcl-shot
make DESTDIR="$dest" install
cd "$dest"
/sbin/makepkg
