#!/bin/sh
# Clone (or update) the reference repositories and toolchain into third_party/.
# third_party/ is git-ignored; nothing here is vendored into this repository.
set -eu
cd "$(dirname "$0")/.."
mkdir -p third_party
fetch() {  # fetch <dir> <url> [branch]
	if [ -d "third_party/$1/.git" ]; then
		git -C "third_party/$1" pull --ff-only --quiet || echo "warning: could not update $1" >&2
	else
		git clone --quiet --depth 1 ${3:+-b "$3"} "$2" "third_party/$1"
	fi
}
fetch oscar64          https://github.com/sdwfrost/oscar64.git f256k-support
fetch f256lib-oscar64  https://github.com/sdwfrost/f256lib-oscar64.git
fetch OscarTutorials   https://github.com/drmortalwombat/OscarTutorials.git
fetch F256_MicroKernel https://github.com/ghackwrench/F256_MicroKernel.git
fetch FoenixMgr        https://github.com/FoenixRetro/FoenixMgr.git
fetch junior-emulator  https://github.com/FoenixRetro/junior-emulator.git
fetch Documentation    https://github.com/FoenixRetro/Documentation.git
fetch K816             https://github.com/X65/K816.git
