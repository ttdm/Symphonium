#!/bin/bash
# Downloads what is too big for git: the libraries of the built-in sound to libs/external/, and its sound bank to soundbanks/.
# Run it once after cloning, and again when a version changes here. Used as it is by the CI on the 3 systems.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"

# ---- Libraries: a commit is also the checksum of its files ----

library() # name, repository, commit, paths to keep...
{
    local folder="$root/libs/external/$1" url="$2" commit="$3" version
    shift 3
    version="$commit $(git hash-object "$root/scripts/get-dependencies.sh" "$root/libs/fluidsynth/symphonium.patch" | tr '\n' ' ')"
    if [ "$(cat "$folder/.version" 2>/dev/null)" = "$version" ]; then return; fi
    rm -rf "$folder"
    mkdir -p "$folder"
    git -C "$folder" init -q
    git -C "$folder" config core.autocrlf false
    git -C "$folder" remote add origin "$url"
    git -C "$folder" fetch -q --depth 1 origin "$commit"
    git -C "$folder" checkout -q "$commit" -- "$@"
    if [ "$(type -t "change_${folder##*/}")" = function ]; then (cd "$folder" && "change_${folder##*/}"); fi
    rm -rf "$folder/.git"
    echo "$version" > "$folder/.version"
}

# only the synthesizer, see libs/fluidsynth/symphonium/README
change_fluidsynth()
{
    git apply "$root/libs/fluidsynth/symphonium.patch"
    rm -f src/*.c src/bindings/*.c src/drivers/*.{c,m} src/drivers/fluid_oboe.cpp src/midi/fluid_{midi_router,seq,seqbind}.c src/midi/*.cpp \
        src/rvoice/fluid_limiter.c src/rvoice/fluid_limiter_impl.* src/rvoice/fluid_rev_signalsmith* src/sfloader/fluid_dls.cpp src/utils/fluid_{module,sys_embedded}.*
}

library fluidsynth https://github.com/FluidSynth/fluidsynth 38a823746e55b19aa703efaecd5933e214bc2d6f src include LICENSE AUTHORS & # 2.6.4
library gcem https://github.com/kthohr/gcem 012ae73c6d0a2cb09ffe86475f5c6fba3926e200 include LICENSE NOTICE.txt &
library stb https://github.com/nothings/stb 21866938dc8288aec83f31bb02e655a0d3847cd7 stb_vorbis.c &
library miniaudio https://github.com/mackron/miniaudio 877ea4a7c2601c7b0f2a44e83dfac42e6470fea6 miniaudio.h LICENSE & # 0.11.26
library bzip2 https://gitlab.com/bzip2/bzip2.git 6a8690fc8d26c815e798c588f796eabe9d684cf0 \
    {blocksort,bzlib,compress,crctable,decompress,huffman,randtable}.c {bzlib,bzlib_private}.h LICENSE & # 1.0.8
library 7zip https://github.com/ip7z/7zip 839151eaaad24771892afaae6bac690e31e58384 \
    C/{7zArcIn,7zBuf,7zCrc,7zCrcOpt,7zDec,7zStream,Alloc,Bcj2,Bra,Bra86,CpuArch,Delta,Lzma2Dec,LzmaDec,Sha256,Sha256Opt,Xz,XzCrc64,XzCrc64Opt,XzDec}.c \
    C/{7z,7zBuf,7zCrc,7zTypes,7zWindows,Alloc,Bcj2,Bra,Compiler,CpuArch,Delta,Lzma2Dec,LzmaDec,Ppmd,Ppmd7,Precomp,RotateDefs,Sha256,Xz,XzCrc64}.h \
    DOC/lzma.txt & # 26.00, public domain
for job in $(jobs -p); do wait "$job"; done # stops if one of them failed

# ---- Sound bank: GeneralUser GS 2.0.3, 31 MB ----

folder="$root/soundbanks"
base=https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/684543d5e5efaef08d02be50dcda8d552478fa60 # one version, forever

sha256() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1 | tr -d '\\'; }

get() # remote name, local name, sha256
{
    local file="$folder/$2"
    if [ -f "$file" ] && [ "$(sha256 "$file")" = "$3" ]; then return; fi
    curl -fL --retry 3 -o "$file.download" "$base/$1"
    if [ "$(sha256 "$file.download")" != "$3" ]; then
        rm "$file.download"
        echo "$1 is not the expected file" >&2
        exit 1
    fi
    mv "$file.download" "$file"
}

mkdir -p "$folder"
get GeneralUser-GS.sf2 GeneralUser-GS.sf2 9575028c7a1f589f5770fccc8cff2734566af40cd26ed836944e9a5152688cfe
get documentation/LICENSE.txt GeneralUser-GS-license.txt 7b32efefdf95ce38a043799f0659853ddc00fbaa14d8c50f0aca16b9b8b405be
echo "libs/external and soundbanks are ready"
