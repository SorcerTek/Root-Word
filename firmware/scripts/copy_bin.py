# After a build, copy the app image to dist/ so it is easy to find and to put on
# the SD card for M5 Launcher:
#   dist/RootWord-<env>.bin           always the latest build
#   dist/RootWord-<env>-v<version>.bin  the same file, named with its version
import shutil
from pathlib import Path

Import("env")  # noqa: F821  (provided by PlatformIO)


def copy_bin(source, target, env):
    src = Path(str(target[0]))
    dist = Path(env.subst("$PROJECT_DIR")) / "dist"
    dist.mkdir(exist_ok=True)
    name = f"RootWord-{env.subst('$PIOENV')}"
    version = env.GetProjectOption("custom_version", "dev")
    for dst in (dist / f"{name}.bin", dist / f"{name}-v{version}.bin"):
        shutil.copyfile(src, dst)
        print(f"Root Word: copied {src.name} -> {dst}")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", copy_bin)  # noqa: F821
