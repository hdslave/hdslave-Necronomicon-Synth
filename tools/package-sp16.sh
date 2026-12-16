#!/bin/sh
# The SP-16 edition's release ZIP, through the sp16plugins packager (it checks the ARM ELF and the stick's layout):
#   tools/package-sp16.sh <sp16plugins checkout> build/Necronomicon-sp16.clap build/Necronomicon-<version>.zip
# Plugins/Necronomicon.clap, and in PluginDocs/hdslave Necronomicon-docs/ the control guide with its pictures, the
# plug-in licence, the third-party notes and every licence text.
set -eu
if [ "$#" -ne 3 ]; then
    echo "Usage: $0 <sp16plugins checkout> <unit .clap> <output.zip>" >&2
    exit 2
fi
case "$3" in
    *.zip) ;;
    *) echo "Output must have a .zip extension" >&2; exit 2 ;;
esac
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$stage/docs/licenses"
cp "$2" "$stage/Necronomicon.clap"
cp "$repo"/docs/control-guides/sp16/README.md "$repo"/docs/control-guides/sp16/*.png "$stage/docs/"
cp "$repo/LICENSE.txt" "$repo/THIRD_PARTY.md" "$stage/docs/"
cp "$repo"/licenses/*.txt "$stage/docs/licenses/"
cp "$repo/third_party/clap/LICENSE" "$stage/docs/licenses/MIT-CLAP.txt"
sh "$1/template/package.sh" --name "hdslave Necronomicon" "$stage/Necronomicon.clap" "$stage/docs" "$3"
