"""build_cp_firmware.py - build the ESP-Hosted coprocessor firmware.

The P4 reaches its Wi-Fi through a coprocessor on the board - the C6 -
and the two sides of that link have to speak the same protocol.  The host
side is the esp-hosted component in `managed_components`; this script
builds the *coprocessor* side out of that very directory, so the two can
never drift apart: whatever version the P4's build resolved is what the
coprocessor is built from.

The coprocessor project lives in `cp_firmware/`.  It is a plain ESP-IDF
project - it gets the component with an "override_path" in its manifest,
so the component manager uses the directory as it is instead of fetching
a copy of it from the registry.  (An overriding component is not copied
and not linked into the managed components: the component manager builds
from the directory itself, and re-reads it on every build.)

**Why not a PlatformIO environment of its own.**  A second environment in
this project would share the project's `dependencies.lock` and
`managed_components` with the P4's build, and the two have different
dependency sets: the coprocessor needs none of the P4's display drivers
and the P4 needs none of the coprocessor's.  Whichever environment ran
last would leave the other one re-resolving its components - which means
downloading them again, and the build stops working offline.  A project
of its own keeps the two apart, and the one thing they share - the
esp-hosted component - is shared by path, not by a copy.

**The build.**  PlatformIO's IDF builder is not used here (it is built for
the P4's own project, with the P4's sdkconfig and its component set), so
this script drives CMake and Ninja itself, the way the IDF does it:

    cmake -S cp_firmware -B cp_firmware/build -G Ninja -DIDF_TARGET=esp32c6 ...
    ninja -C cp_firmware/build network_adapter.elf

The IDF, the toolchain and the IDF's own Python (the one with Kconfig's
kconfgen and the component manager in it) all come from the PlatformIO
installation, so nothing else has to be installed.

The image is made here and not by the IDF: the IDF turns the ELF into a
flashable image with esptool, and its Python environment does not have
esptool in it - PlatformIO keeps esptool in its own.  So the ELF is built
here and converted with PlatformIO's esptool, the same one that makes the
P4's own image.

**What comes out.**  The coprocessor's binary is copied into
`wled00/data`, under a name the P4 looks for (`network_adapter*.bin` -
see wled00/ota_littlefs.cpp), from where it rides into the filesystem
image.  The board finds it at boot and pushes it to the coprocessor over
the hosted link, which is how a coprocessor whose firmware is too old for
the host library gets replaced.

The script runs before the build (it is a `pre:` script), so the binary
is in place before the filesystem image is made.

**Failures do not stop the build.**  A coprocessor image is an extra: the
P4's firmware is complete without it, and a build that stops here would
leave the developer with no firmware at all.  So a failure is reported
and the build goes on.  Set `build_cp_firmware = strict` in the
environment to have it stop the build instead.
"""

import os
import re
import shutil
import subprocess

Import("env")  # noqa: F821  (injected by SCons)

project_dir = env.subst("$PROJECT_DIR")

CP_DIR = os.path.join(project_dir, "cp_firmware")
CP_BUILD_DIR = os.path.join(CP_DIR, "build")
CP_TARGET = "esp32c6"
CP_PROJECT = "network_adapter"
CP_TARGET_NAME = "build_cp_firmware"

STRICT = str(env.GetProjectOption("build_cp_firmware", "")).lower() == "strict"


def fail(message):
    """Report a problem.  In strict mode the build stops here."""
    print("[cp-firmware] %s" % message)
    if STRICT:
        env.Exit(1)


def package_dir(name):
    try:
        return env.PioPlatform().get_package_dir(name)
    except Exception:  # noqa: BLE001  (a build must not stop here)
        return None


def idf_version(idf_dir):
    """The IDF's version - it names the Python environment with it."""
    path = os.path.join(idf_dir, "tools", "cmake", "version.cmake")
    if not os.path.isfile(path):
        return None
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        text = f.read()
    parts = []
    for name in ("MAJOR", "MINOR", "PATCH"):
        match = re.search(r"set\s*\(\s*IDF_VERSION_%s\s+(\d+)" % name, text)
        if not match:
            return None
        parts.append(match.group(1))
    return ".".join(parts)


def idf_python(core_dir, version):
    """The IDF's own Python - the one with kconfgen and the component
    manager in it.  The IDF's builder keeps it in a directory of its own,
    named after the IDF's version."""
    venv = os.path.join(core_dir, "penv", ".espidf-%s" % version)
    for sub, exe in (("Scripts", "python.exe"), ("bin", "python")):
        path = os.path.join(venv, sub, exe)
        if os.path.isfile(path):
            return path
    return None


def esp_hosted_version():
    """The version of the esp-hosted component the P4's build resolved.

    It is in the project's dependencies.lock - the file the component
    manager writes when it resolves the manifest in wled00/idf_component.yml.
    """
    lock = os.path.join(project_dir, "dependencies.lock")
    if not os.path.isfile(lock):
        return None
    with open(lock, "r", encoding="utf-8", errors="replace") as f:
        text = f.read()
    # The block of the esp-hosted component, and the version in it.
    match = re.search(
        r"^  espressif/esp_hosted:\n(?:^(?:    .*)?\n)*?^    version: ['\"]?([^'\"\n]+)",
        text,
        re.MULTILINE,
    )
    return match.group(1).strip() if match else None


def pio_python(core_dir):
    """PlatformIO's own Python - the one that has esptool in it."""
    for sub, exe in (("Scripts", "python.exe"), ("bin", "python")):
        path = os.path.join(core_dir, "penv", sub, exe)
        if os.path.isfile(path):
            return path
    return None


def sdkconfig_value(sdkconfig, name, default=None):
    """One value out of the resolved sdkconfig."""
    if not os.path.isfile(sdkconfig):
        return default
    with open(sdkconfig, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith(name + "="):
                value = line.split("=", 1)[1].strip().strip('"')
                return value
    return default


def run(cmd, env_vars):
    """Run a command and report what it printed."""
    printable = " ".join(os.path.basename(c) for c in cmd)
    print("[cp-firmware] %s" % printable)
    environ = dict(os.environ)
    environ.update(env_vars)
    try:
        result = subprocess.run(
            cmd,
            env=environ,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
        )
    except OSError as exc:
        fail("could not run %s: %s" % (printable, exc))
        return False
    output = (result.stdout or "").strip()
    if output:
        for line in output.splitlines():
            print("[cp-firmware]   %s" % line)
    if result.returncode != 0:
        fail("%s failed (exit code %d)" % (printable, result.returncode))
        for name in ("PYTHONPATH", "PYTHONHOME", "VIRTUAL_ENV"):
            print("[cp-firmware]   %s=%r" % (name, os.environ.get(name)))
        return False
    return True


def build_coprocessor():
    """Build the coprocessor's firmware.  True when it was built."""
    # The coprocessor is the P4's.  Other environments in this tree have no
    # coprocessor, and building one for them would be pointless work.
    mcu = str(env.subst("$BOARD_MCU"))
    if "esp32p4" not in mcu.lower():
        print("[cp-firmware] not a P4 environment - no coprocessor to build")
        return True

    if not os.path.isdir(CP_DIR):
        fail("the coprocessor project (%s) is not there" % CP_DIR)
        return False

    idf_dir = package_dir("framework-espidf")
    if not idf_dir:
        fail("the ESP-IDF package is not installed")
        return False
    idf_dir = os.path.abspath(idf_dir)

    version = idf_version(idf_dir)
    if not version:
        fail("the ESP-IDF's version could not be read")
        return False

    core_dir = env.subst("$PROJECT_CORE_DIR")
    python = idf_python(core_dir, version)
    if not python:
        fail("the IDF's Python (penv/.espidf-%s) is not there" % version)
        return False

    toolchain = package_dir("toolchain-riscv32-esp")
    cmake_dir = package_dir("tool-cmake")
    ninja_dir = package_dir("tool-ninja")
    if not (toolchain and cmake_dir and ninja_dir):
        fail("the toolchain, cmake or ninja package is missing")
        return False

    cmake = os.path.join(cmake_dir, "bin", "cmake.exe" if os.name == "nt" else "cmake")
    ninja = os.path.join(ninja_dir, "ninja.exe" if os.name == "nt" else "ninja")

    # The IDF finds its compiler by name, in the PATH: the toolchain's bin
    # directory has to be on it.  The IDF's own Python has to be there too
    # - the build calls it for Kconfig and for the component manager.
    path_dirs = [
        os.path.join(toolchain, "bin"),
        os.path.dirname(ninja),
        os.path.dirname(cmake),
        os.path.dirname(python),
    ]
    env_vars = {
        "PATH": os.pathsep.join(path_dirs + [os.environ.get("PATH", "")]),
        "IDF_PATH": idf_dir,
        "IDF_TOOLS_PATH": os.path.join(core_dir, "packages"),
        "IDF_TARGET": CP_TARGET,
    }
    # The IDF reads its defaults from the environment variable
    # SDKCONFIG_DEFAULTS - and the P4's build has set that to the P4's own
    # files, which are not the coprocessor's (and are not even in the
    # coprocessor's directory).  So it is set here, to the coprocessor's:
    # the settings it shares and the C6's.
    env_vars["SDKCONFIG_DEFAULTS"] = ";".join(
        [
            os.path.join(CP_DIR, "sdkconfig.defaults"),
            os.path.join(CP_DIR, "sdkconfig.defaults.%s" % CP_TARGET),
        ]
    )
    rom_elfs = package_dir("tool-esp-rom-elfs")
    if rom_elfs:
        env_vars["ESP_ROM_ELF_DIR"] = rom_elfs

    # The coprocessor's version.  The host library compares its own version
    # with the coprocessor's, and the P4 compares the version in the image
    # with the version the coprocessor reports - so the image has to carry
    # the same version the coprocessor will report once it runs.  That is
    # the version of the component the image is built from.
    cp_version = esp_hosted_version() or "0.0.0"

    sdkconfig = os.path.join(CP_DIR, "sdkconfig")

    cmake_cmd = [
        cmake,
        "-S", CP_DIR,
        "-B", CP_BUILD_DIR,
        "-G", "Ninja",
        "-DIDF_TARGET=%s" % CP_TARGET,
        "-DPYTHON_DEPS_CHECKED=1",
        "-DPYTHON=%s" % python,
        "-DIDF_PATH=%s" % idf_dir,
        "-DSDKCONFIG=%s" % sdkconfig,
        "-DWLED_CP_VERSION=%s" % cp_version,
    ]
    if not run(cmake_cmd, env_vars):
        return False

    # The ELF, and only the ELF: the image is made below.
    elf = os.path.join(CP_BUILD_DIR, "%s.elf" % CP_PROJECT)
    if not run([ninja, "-C", CP_BUILD_DIR, "%s.elf" % CP_PROJECT], env_vars):
        return False
    if not os.path.isfile(elf):
        fail("the coprocessor's ELF (%s) was not produced" % elf)
        return False

    # The image.  The settings come out of the resolved sdkconfig, so they
    # are the ones the coprocessor was configured with.
    esptool_python = pio_python(core_dir)
    if not esptool_python:
        fail("PlatformIO's Python (penv) is not there")
        return False
    binary = os.path.join(CP_BUILD_DIR, "%s.bin" % CP_PROJECT)
    page_size = sdkconfig_value(sdkconfig, "CONFIG_MMU_PAGE_SIZE", "0x10000")
    try:
        page_size = int(page_size, 0)
    except (TypeError, ValueError):
        page_size = 0x10000
    esptool_cmd = [
        esptool_python,
        "-m", "esptool",
        "--chip", CP_TARGET,
        "elf2image",
        "--flash-mode", sdkconfig_value(sdkconfig, "CONFIG_ESPTOOLPY_FLASHMODE", "dio"),
        "--flash-freq", sdkconfig_value(sdkconfig, "CONFIG_ESPTOOLPY_FLASHFREQ", "80m"),
        "--flash-size", sdkconfig_value(sdkconfig, "CONFIG_ESPTOOLPY_FLASHSIZE", "4MB"),
        "--elf-sha256-offset", "0xb0",
        "--flash-mmu-page-size", "%dKB" % (page_size // 1024),
        "--min-rev-full", "0",
        "--max-rev-full", "99",
        "-o", binary,
        elf,
    ]
    if not run(esptool_cmd, env_vars):
        return False
    if not os.path.isfile(binary):
        fail("the coprocessor's binary (%s) was not produced" % binary)
        return False

    # Next to the P4's own firmware, under the name the board looks for.
    # The name carries the version, so the file says which coprocessor
    # it carries.
    #
    # It is deliberately not put into the filesystem image: the image is
    # built from the same directory for both builds, the Arduino build
    # has no coprocessor to update, and the filesystem does not have the
    # room for it anyway (the web interface alone fills the partition).
    # The board is given the file through its own file manager.
    name = "network_adapter_%s.bin" % cp_version.replace(".", "_")
    out_dir = os.path.join(project_dir, "build_output", "firmware")
    if not os.path.isdir(out_dir):
        os.makedirs(out_dir)
    shutil.copyfile(binary, os.path.join(out_dir, name))
    print(
        "[cp-firmware] the coprocessor's firmware (version %s) is in %s"
        % (cp_version, os.path.relpath(os.path.join(out_dir, name), project_dir))
    )
    return True


def build_coprocessor_action(*args, **kwargs):
    """The action SCons runs for the target.  SCons calls an action with
    the target, the sources and the environment; none of them are of any
    use here.  It must not return anything: SCons reads a return value
    as an error."""
    build_coprocessor()


# The menu entry.  PlatformIO's IDE lists the targets a project has, and
# this is the one that builds the coprocessor's firmware on its own -
# for when the coprocessor's firmware is what changed and the P4's is
# not.
env.AddCustomTarget(
    name=CP_TARGET_NAME,
    dependencies=None,
    actions=[
        env.VerboseAction(
            build_coprocessor_action,
            "Building the ESP-Hosted coprocessor firmware for the %s" % CP_TARGET,
        )
    ],
    title="Build Coprocessor Firmware",
    description=(
        "Build the ESP-Hosted coprocessor firmware (the %s) from the esp-hosted "
        "component in managed_components" % CP_TARGET
    ),
    always_build=True,
)

# Part of the build: the P4's firmware is built with the coprocessor's
# firmware, so that the two are always the same version of the protocol.
# The target above is the same build, on its own - so when that is what
# was asked for, this is left to it.
if CP_TARGET_NAME not in COMMAND_LINE_TARGETS:
    build_coprocessor()
