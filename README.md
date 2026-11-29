# kpmerge

[![CI](https://github.com/salty-flower/kpmerge/actions/workflows/ci.yml/badge.svg)](https://github.com/salty-flower/kpmerge/actions/workflows/ci.yml)

A Qt desktop tool that shows what merging two KeePassXC databases would change,
lets you accept or drop each change,
and only then writes the merged file.

The merge itself is not reimplemented.
kpmerge links KeePassXC 2.8.0's own core library
and runs the same `Merger` class that `keepassxc-cli merge` and the KeePassXC GUI use,
so "accept everything" produces exactly what `keepassxc-cli merge` produces.
The test suite checks that against the real `keepassxc-cli` binary.

## Install and run

kpmerge is distributed as a Nix flake for Linux (x86_64, aarch64) and Apple Silicon macOS:

```sh
nix run github:salty-flower/kpmerge -- A.kdbx B.kdbx       # try it
nix profile install github:salty-flower/kpmerge           # install `kpmerge`
```

On NixOS or Home Manager, add the flake as an input and use `inputs.kpmerge.packages.${system}.default`.

Building the package also runs the test suite.
On Linux, CI builds and tests every push; the macOS build is defined but not yet tested on real hardware.
Native macOS and Windows downloads are not available yet.

Try it on copies of your databases first.

## What it shows

- New, changed and moved entries and groups,
  new custom icons, and database-level custom data.
  KeePassXC's file merge never deletes anything (KDBX files do not store a merge mode),
  so an entry deleted in one file stays in the other.
- For a changed entry: every field that differs, the current value next to the incoming one,
  and which side wins and why (KeePassXC keeps the newer version and moves the other into history).
- For a move: the group path it moves from and to.
- Conflicts KeePassXC resolves silently:
  two versions with the same modification time but different content.
  KeePassXC keeps the version in the file being written and discards the other one, not even into history.
  kpmerge lists these so you can copy values by hand.
- The same for older versions in history:
  when both files hold a version from the same second with different visible content,
  KeePassXC keeps only one (from the file whose current version is newer).
  Versions that differ only in internal bookkeeping are not listed.
  Two different versions from the same second inside one file are listed too:
  merging that entry keeps only one of them.
  These rows update with your selection: if you drop the entry's change, nothing is lost.
- Entries that exist only in the file being written. A merge never touches them.
- KeePassXC merge behaviour that loses or skips data, said out loud:
  - if the file being written keeps unlimited history,
    KeePassXC's merge drops the replaced version of every changed entry instead of moving it into history;
  - for groups, KeePassXC does not merge the "expires" flag or a switch back to built-in icon #0;
    those rows are labelled "KeePassXC does not merge this";
  - a merged entry move keeps the entry's old "moved on" date.
- A move destination marked `*` uses the incoming group names and places;
  a group on that path is renamed or moved by another item you can drop.

Passwords and protected fields stay masked until you tick "Show passwords and protected fields".
UUIDs are never shown; items are named by title and group path.

## Choosing what to merge

- Pick the direction: "Merge B into A" writes A, "Merge A into B" writes B.
- Every change has a checkbox.
  Dependencies are followed automatically:
  dropping a new group drops the new entries and moves into it,
  and accepting such an entry re-selects its group.
  The same applies to custom icons, to `{REF:…}` field references between new entries,
  and to group moves that would otherwise put a group inside its own subtree.
- Database-level custom data is accepted or dropped as one unit,
  because KeePassXC decides it with one timestamp for the whole set.
- To honour a dropped change, kpmerge edits a private in-memory copy of the source database
  so that KeePassXC's `Merger` has nothing to do for that item,
  then runs `Merger` unchanged.

## Writing safely

When you press "Write merged file":

1. If the target file changed on disk since it was unlocked, nothing is written.
2. The merged database is encrypted in memory and decrypted again,
   and the merge is re-run against it.
   The only differences left must be exactly the changes you dropped,
   and every entry you did not select a change for must still have the same fields and history;
   otherwise nothing is written.
3. A backup copy of the current file is written next to it
   (`<name>.<timestamp>.kpmerge-backup.kdbx`, unless you untick it).
4. The verified bytes are written atomically (`QSaveFile`) with the file's permissions kept,
   and read back to confirm.

Nothing decrypted is ever written to disk.
"B uses the same password and key file as A" reuses A's composite key,
like `keepassxc-cli merge --same-credentials`.
Password fields are cleared as soon as the key is built;
KeePassXC's key objects keep only the hash.
kpmerge points KeePassXC's settings at its own file
(`~/.config/kpmerge/keepassxc-core.ini`),
so your KeePassXC configuration is never read or changed.

Not supported: YubiKey challenge-response, and KDBX 3 / `.kdb` files that KeePassXC itself cannot open.

## Building from source

```sh
nix develop                      # Qt 6, Botan, cmake, ninja, ccache, patched KeePassXC 2.8.0 source
nu kpmerge/build.nu              # configures build/kpmerge and builds the app and the tests
build/kpmerge/kpmerge/kpmerge [A.kdbx] [B.kdbx]
```

`build.nu --debug` builds with KeePassXC's `-Werror` debug flags.
ccache is enabled through KeePassXC's own `WITH_CCACHE` option.

Tests:

```sh
build/kpmerge/kpmerge/kpmerge_tests
QT_QPA_PLATFORM=offscreen build/kpmerge/kpmerge/kpmerge_gui_tests
```

Set `KPMERGE_SCREENSHOT_DIR` to make the GUI test save screenshots.

### How the build links KeePassXC

KeePassXC's CMake assumes it is the top-level project,
so kpmerge is not a normal CMake project that `add_subdirectory`s KeePassXC.
Instead `build.nu` configures KeePassXC's source tree
and passes `-DCMAKE_PROJECT_KeePassXC_INCLUDE=kpmerge/cmake/inject.cmake`.
That hook defers an `include(kpmerge/kpmerge.cmake)` until KeePassXC's top-level CMakeLists has run,
so the kpmerge targets link `keepassxc_core` directly.
Only `keepassxc_core` and kpmerge are built, not the KeePassXC application.

`nix build` builds the same package as `nix run`, tests included.

Without Nix, set `KEEPASSXC_SRC` to a KeePassXC 2.8.0 source tree,
install its build dependencies (Qt 6, Botan 3, zlib, minizip, PCSC-Lite, readline) and Nushell,
and run `nu kpmerge/build.nu`.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE).
kpmerge links KeePassXC, which is licensed under the GPL.
