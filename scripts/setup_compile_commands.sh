#!/usr/bin/env bash
# Regenerate the clangd / cpptools compile database and link it at the repo root.
#
# clangd (Zed, Neovim, Emacs) looks for compile_commands.json in the file's
# directory and its parents — not in build/. Linking it at the root is what makes
# "#include "adapter/..." resolution and completion work for a new file without
# pointing every editor at build/ by hand.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"

cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
ln -sfn build/compile_commands.json compile_commands.json

echo "compile database: $root/build/compile_commands.json"
echo "root link:        $root/compile_commands.json"
echo
echo "Re-run this after adding a new .cpp/.c to CMakeLists.txt, otherwise the new"
echo "file has no entry and its includes will not resolve in the editor."
