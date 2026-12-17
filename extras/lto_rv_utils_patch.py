Import("env")

# Workaround for an upstream ESP-IDF bug: rv_utils_compare_and_set() uses named
# asm labels ("cas"/"fail") inside an always_inline function. When LTO merges
# translation units, the labels collide in the LTRANS object and the assembler
# fails with "symbol `cas' is already defined".
# Numeric local labels (1:/2:) are reusable and fix this. This patches the
# framework header in-place; safe to run on every build.

import os

header = None
idf_path = os.environ.get("IDF_PATH")
if idf_path:
    candidate = os.path.join(
        idf_path, "components/riscv/include/riscv/rv_utils.h"
    )
    if os.path.isfile(candidate):
        header = candidate
if header is None:
    # The platform knows where its packages are, also with a custom
    # packages_dir / PLATFORMIO_PACKAGES_DIR.
    framework_dir = env.PioPlatform().get_package_dir("framework-espidf")
    if framework_dir:
        candidate = os.path.join(
            framework_dir, "components/riscv/include/riscv/rv_utils.h"
        )
        if os.path.isfile(candidate):
            header = candidate

if header is None:
    print("lto_rv_utils_patch: rv_utils.h not found, skipping")
else:
    with open(header, "r", encoding="utf-8") as f:
        src = f.read()
    if '"1: lr.w' in src:
        pass  # already patched
    else:
        patched = (
            src.replace('"cas: lr.w', '"1: lr.w')
            .replace("bne  %0, %3, fail", "bne  %0, %3, 2f")
            .replace("bnez %1, cas", "bnez %1, 1b")
            .replace('"fail:', '"2:')
        )
        if patched != src:
            with open(header, "w", encoding="utf-8") as f:
                f.write(patched)
            print("lto_rv_utils_patch: patched %s" % header)
