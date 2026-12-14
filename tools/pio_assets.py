# PlatformIO pre-build hook.
#
# The UI assets (fonts, icons, logo) compile from a large generated file,
# ~1.3 MB, that used to live at src/gen/assets.cpp. That single file is bigger
# than some AI tools' whole context window, so having it in the source tree
# made the repo painful to analyze. This hook regenerates it into the build
# directory (.pio/) on every build instead, so it is never in src/ for an
# editor or agent to open. The tiny declarations header stays in include/gen.
#
# Generation is deterministic: tools/gen_assets.py produces byte-identical
# output, so nothing about the firmware changes.
Import("env")  # noqa: F821  (injected by PlatformIO/SCons)
import os
import subprocess

project_dir = env.subst("$PROJECT_DIR")
build_dir = env.subst("$BUILD_DIR")
gen_src = os.path.join(build_dir, "gen_src")
os.makedirs(gen_src, exist_ok=True)

gen_env = dict(os.environ)
gen_env["SB_GEN_SRC_DIR"] = gen_src  # emit assets.cpp here, not in src/gen/
# SB_GEN_INC_DIR is left at its default (include/gen): assets.h is tiny and
# stays committed; the generator rewrites it with identical bytes.

python = env.subst("$PYTHONEXE")
print("pio_assets: generating UI assets into", gen_src)
subprocess.check_call([python, os.path.join(project_dir, "tools", "gen_assets.py")], env=gen_env)

# assets.cpp lives outside src/, so add it to the build explicitly, and make
# sure the project include/ dir (holding gen/assets.h) is on its include path.
env.Append(CPPPATH=[os.path.join(project_dir, "include")])
env.BuildSources(os.path.join(build_dir, "gen_obj"), gen_src)
