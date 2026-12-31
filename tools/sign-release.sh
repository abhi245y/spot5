#!/usr/bin/env bash
# spot5 - Signs a release for the in-app updater: checks the app zip, writes update.txt
# (the manifest the core payload checks), signs it with a FIDO key (touch it when it
# blinks) and writes update.sig in the core's format, plus SHA256SUMS. Publishes nothing:
# it prints the gh line to run.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# usage: tools/sign-release.sh VERSION [ZIP] [MIN_FROM]
#   VERSION   e.g. 1.3.0 (the tag is vVERSION; must match the zip's param.json)
#   ZIP       default dist/PPSA99061.zip
#   MIN_FROM  oldest installed version that may update to it (default 0.0.0)
# KEY=~/.ssh/ps5-discord-release-tpm to sign with the spare (default: the ZUKEY). The keys
# are Dcord's; the namespace keeps the two projects' releases apart.
set -euo pipefail

version=${1:?usage: tools/sign-release.sh VERSION [ZIP] [MIN_FROM]}
zip=${2:-dist/PPSA99061.zip}
min_from=${3:-0.0.0}
key=${KEY:-$HOME/.ssh/ps5-discord-release-zukey}
out=dist/release-v$version
asset=PPSA99061.zip

[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && $min_from =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || {
    echo "sign-release: versions are three numbers, such as 1.3.0" >&2
    exit 2
}
if git rev-parse -q --verify "refs/tags/v$version" >/dev/null; then
    echo "sign-release: tag v$version exists already: a new zip needs a new version" >&2
    exit 1
fi
remote=0
git ls-remote --exit-code --tags origin "refs/tags/v$version" >/dev/null || remote=$?
if (( remote != 2 )); then
    echo "sign-release: tag v$version is taken, or origin could not be asked" >&2
    exit 1
fi
mkdir -p "$out"
cp "$zip" "$out/$asset"

# What the core's reader takes (helper/update_zip.cpp).
python3 -I - "$out/$asset" "$version" <<'PY'
import json, os, stat, sys, zipfile
path, version = sys.argv[1:]
users = ("config.json", "cspot-creds.json", "settings.json", "home.json", "library.json", "searches.json",
         "now-playing.json", "web-player-ids.json", "covers", "update-check.json", "update-pending")
if os.path.getsize(path) > 256 << 20:
    sys.exit("sign-release: the zip is too large")
with zipfile.ZipFile(path) as z:
    if z.comment:
        sys.exit("sign-release: the zip has a comment")
    if len(z.infolist()) > 4096 or sum(i.file_size for i in z.infolist()) > 512 << 20:
        sys.exit("sign-release: too many or too large files")
    names = set()
    for i in z.infolist():
        n = i.filename
        part = n.rstrip("/").split("/")
        if len(n.encode()) > 512 or any(len(p.encode()) > 200 for p in part):
            sys.exit(f"sign-release: the name {n} is too long")
        if (part[0] != "PPSA99061" or any(p in ("", ".", "..") for p in part) or "\\" in n or n in names
                or len(part) > 17):
            sys.exit(f"sign-release: bad entry {n}")
        if len(part) > 1 and (part[1].lower().removesuffix(".tmp") in users or part[1] == "build-label.txt"):
            sys.exit(f"sign-release: {n} must not be in a release")
        if i.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            sys.exit(f"sign-release: {n} is neither stored nor deflated")
        mode = i.external_attr >> 16
        if stat.S_IFMT(mode) not in (0, stat.S_IFREG, stat.S_IFDIR) or mode & 0o777 != 0o777:
            sys.exit(f"sign-release: {n} is a link or not 0777 (tools/zip-open-modes.py)")
        names.add(n)
    for need in ("eboot.bin", "sce_sys/param.json", "assets/spot5-core.elf"):
        entry = "PPSA99061/" + need
        if entry not in names or not z.getinfo(entry).file_size:
            sys.exit(f"sign-release: missing or empty {need}")
    param = json.loads(z.read("PPSA99061/sce_sys/param.json"))
    inside = ".".join(str(int(p)) for p in param["contentVersion"].split("."))
    if param["titleId"] != "PPSA99061" or inside != version:
        sys.exit(f"sign-release: the zip is {param['titleId']} {inside}, not {version}")
PY

sha=$(sha256sum "$out/$asset" | cut -d' ' -f1)
size=$(stat -c %s "$out/$asset")
printf 'spot5-update 1\nversion %s\nasset %s\nsize %s\nsha256 %s\nmin_from %s\n' \
    "$version" "$asset" "$size" "$sha" "$min_from" > "$out/update.txt"

rm -f "$out/update.txt.sig"
echo "sign-release: touch the key to sign"
ssh-keygen -Y sign -n spot5-release -f "$key" "$out/update.txt"
ssh-keygen -Y check-novalidate -n spot5-release -s "$out/update.txt.sig" < "$out/update.txt"

# update.sig: flags (1), counter (4), r (32), s (32), from the SSHSIG's signature.
python3 -I - "$out/update.txt.sig" "$out/update.sig" <<'PY'
import base64, struct, sys
armored = open(sys.argv[1]).read().split("\n")
blob = base64.b64decode("".join(l for l in armored if l and not l.startswith("-----")))
def take(b, at):
    (n,) = struct.unpack(">I", b[at:at + 4])
    return b[at + 4:at + 4 + n], at + 4 + n
assert blob[:6] == b"SSHSIG"
at = 10  # magic and version
_, at = take(blob, at)  # public key
_, at = take(blob, at)  # namespace
_, at = take(blob, at)  # reserved
_, at = take(blob, at)  # hash algorithm
sig, _ = take(blob, at)
kind, at = take(sig, 0)
assert kind == b"sk-ecdsa-sha2-nistp256@openssh.com", kind
ecdsa, at = take(sig, at)
flags, counter = sig[at], struct.unpack(">I", sig[at + 1:at + 5])[0]
r, rat = take(ecdsa, 0)
s, _ = take(ecdsa, rat)
r, s = int.from_bytes(r, "big"), int.from_bytes(s, "big")
with open(sys.argv[2], "wb") as f:
    f.write(bytes([flags]) + struct.pack(">I", counter) + r.to_bytes(32, "big") + s.to_bytes(32, "big"))
PY
rm "$out/update.txt.sig"
(cd "$out" && sha256sum "$asset" update.txt update.sig > SHA256SUMS)

echo "sign-release: $out ready. Publish with:"
echo "  gh release create v$version --target <commit> --latest --title v$version --notes-file <notes> \\"
echo "    $out/$asset $out/update.txt $out/update.sig $out/SHA256SUMS"
