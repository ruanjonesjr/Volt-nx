# Yuzu source dependency

The complete Yuzu source tree is tracked as the `third_party/yuzu` Git submodule, pinned to commit `7ffac53c9e67fa18d067114a8eb3e77c74bba68f` from the public `yuzu-emu-mirror/yuzu-mainline` archive.

Initialize it with:

```sh
git submodule update --init --recursive
```

Yuzu is GPL-3.0-or-later. Preserve its `LICENSE.txt`, copyright notices, and corresponding source notices when distributing modified binaries or source. This pin is source vendoring only: VOLT-NX still needs explicit build-system integration, Android adaptation, and runtime testing before any Yuzu subsystem can be called integrated or functional.
