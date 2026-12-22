# PlatformIO (a pre script): builds the C sources of FAAD2 (third_party/faad2, a git submodule) with the switches that CMakeLists.txt gives the library for the tests on the computer.
# Keep both lists the same: what is tested on the computer is what runs on the board.
#
# The objects are made with the environment of the project and the defines and include paths of FAAD2 given for these objects only (an environment cloned here would have the
# compiler of the computer: the compiler of the board is set up after the pre scripts; the first version of this script did that and the linker refused the objects).
Import("env")
import os
from SCons.Node import FS

faad = os.path.join(env["PROJECT_DIR"], "third_party", "faad2")
libfaad = os.path.join(faad, "libfaad")
if not os.path.exists(os.path.join(libfaad, "decoder.c")):
    env.Exit("third_party/faad2 is empty: run  git submodule update --init")

defines = [
    "LC_ONLY_DECODER",  # AAC LC (and HE-AAC through SBR); no MAIN, LTP, SSR, LD, DRM
    "SBR_LOW_POWER",    # SBR without parametric stereo (the full form keeps 40 to 65 KB on the stack)
    ("HAVE_INTTYPES_H", "1"),
    ("HAVE_MEMCPY", "1"),
    ("HAVE_STRING_H", "1"),
    ("HAVE_STRINGS_H", "1"),
    ("HAVE_SYS_STAT_H", "1"),
    ("HAVE_SYS_TYPES_H", "1"),
    ("PACKAGE_VERSION", env.StringifyMacro("2.11.4")),
]
paths = [libfaad, os.path.join(faad, "include")]

nodes = env.CollectBuildFiles(os.path.join("$BUILD_DIR", "faad2"), libfaad, "+<*.c>")
objects = [env.Object(node, CPPDEFINES=defines, CPPPATH=paths) if isinstance(node, FS.File) else node for node in nodes]
DefaultEnvironment().Append(PIOBUILDFILES=objects)
