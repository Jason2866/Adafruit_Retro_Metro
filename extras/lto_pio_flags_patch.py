Import("env")

# Workaround for a PlatformIO ESP-IDF builder issue: espidf.py merges the
# project's compile flags (project_flags) into the global SCons environment.
# With CONFIG_COMPILER_LTO_COMPILETIME=y the project target carries -flto,
# so that flag leaks into *every* IDF component and bypasses ESP-IDF's
# per-component LTO exclusions (components with linker fragments / NO_LTO).
# LTO-compiling fragment-placed components produces .dram1.N section-type
# conflicts at link time.
#
# Components that are meant to be LTO-compiled still receive -flto through
# their own compileCommandFragments in prepare_build_envs(), so stripping
# -flto from the globally merged project flags restores the intended scope.
# This patches the platform builder script in-place; safe to run on every
# build (idempotent).

import glob
import os

MARKER = "# LTO flags are scoped per-component via compileCommandFragments"

patched = []
for path in glob.glob(
    os.path.expanduser("~/.platformio/platforms/espressif32*/builder/frameworks/espidf.py")
):
    with open(path, "r", encoding="utf-8") as f:
        src = f.read()
    if MARKER in src:
        continue
    anchor = "project_flags = get_app_flags(project_config, default_config)"
    if anchor not in src:
        print("lto_pio_flags_patch: anchor not found in %s, skipping" % path)
        continue
    replacement = anchor + """

# LTO flags are scoped per-component via compileCommandFragments; do not let
# the project's -flto leak into the global env and override per-component
# exclusions (LDFRAGMENTS / NO_LTO) in prepare_build_envs().
for _lto_key in ("ASPPFLAGS", "CFLAGS", "CXXFLAGS"):
    project_flags[_lto_key] = [
        _f for _f in project_flags.get(_lto_key, [])
        if not (isinstance(_f, str) and _f.startswith("-flto"))
    ]"""
    src = src.replace(anchor, replacement, 1)
    with open(path, "w", encoding="utf-8") as f:
        f.write(src)
    patched.append(path)

if patched:
    for p in patched:
        print("lto_pio_flags_patch: patched %s" % p)
else:
    print("lto_pio_flags_patch: nothing to patch")
