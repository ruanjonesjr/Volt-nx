# Yuzu source dependency

The complete Yuzu source tree is tracked as the `third_party/yuzu` Git submodule, pinned to commit `7ffac53c9e67fa18d067114a8eb3e77c74bba68f` from the public `yuzu-emu-mirror/yuzu-mainline` archive.

Initialize it with:

```sh
git submodule update --init --recursive
```

Yuzu contains components with different SPDX terms: the core tree includes GPL-2.0-or-later files, while the Android frontend JNI files include GPL-3.0-or-later files. Preserve each file's SPDX/copyright notices, the upstream `LICENSE.txt`, and all applicable license texts when modifying or distributing source or binaries. This pin is source vendoring only: VOLT-NX still needs explicit build-system integration, Android adaptation, and runtime testing before any Yuzu subsystem can be called integrated or functional.
