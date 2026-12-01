# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
#
# extra_scripts (pre:) of the env "hil": compiles the HIL suite of l9963e-lib
# (test/hil/test_hil.c, hil_common.c) and its Unity copy into the firmware.
# The library repository is checked out completely in .pio/libdeps, so the tests always
# match the library version in use.
import json
import os

Import("env")  # noqa: F821 (SCons)


def find_lib():
    # pre: script, so the library builders do not exist yet; lib_deps are installed already
    libdeps = os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"))  # noqa: F821
    if not os.path.isdir(libdeps):
        return None
    for name in sorted(os.listdir(libdeps)):
        path = os.path.join(libdeps, name)
        manifest = os.path.join(path, "library.json")
        if os.path.isfile(manifest):
            with open(manifest, encoding="utf-8") as f:
                if json.load(f).get("name") == "l9963e-lib":
                    return path
    return None


lib = find_lib()
if lib is None:
    raise SystemExit("hil_sources.py: l9963e-lib not in .pio/libdeps")

test_dir = os.path.join(lib, "test")
here = os.path.dirname(os.path.abspath(env.subst("$PROJECT_DIR/scripts/hil_sources.py")))  # noqa: F821
# first in the path: our unity_config.h wins over the one of the framework (UNITY_INCLUDE_CONFIG_H)
env.Prepend(CPPPATH=[os.path.join(here, "hil_unity")])  # noqa: F821
env.Append(  # noqa: F821
    CPPPATH=[os.path.join(lib, "include"), os.path.join(test_dir, "hil"), os.path.join(test_dir, "vendor", "unity")],
    CPPDEFINES=["UNITY_INCLUDE_CONFIG_H"],
)
env.BuildSources(  # noqa: F821
    os.path.join("$BUILD_DIR", "l9963e_hil"),
    test_dir,
    src_filter=["-<*>", "+<hil/test_hil.c>", "+<hil/hil_common.c>", "+<vendor/unity/unity.c>"],
)
print("hil_sources.py: HIL suite from " + test_dir)
