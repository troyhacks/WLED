"""make_bundle.py - collect the flash files for someone else.

The build leaves four images in the build directory, at four offsets, and the
factory image (all four in one file, to be written at 0x0).  This collects
them, with the flashing script, the notes and the checksums, into one folder
that can be handed over as it is.

    pio run -e esp32p4_idf_rev3
    python pio-scripts/make_bundle.py esp32p4_idf_rev3 [folder]

The environments it knows about are the pure ESP-IDF ones:

    esp32p4_idf        the ESP32-P4 - the older chip, before the rev 3
    esp32p4_idf_rev3   the ESP32-P4 rev 3
    esp32s31_idf       the ESP32-S31
    esp32s3_idf        the ESP32-S3

What differs between them is the chip (esptool wants its name), where that
chip's ROM looks for the bootloader (0x2000 on all of them but the S3, which
looks at 0x0), and the notes that go with it.  The flashing script and the
notes are written from one template each, with the values of the environment
filled in, so there is one text to keep correct and not four.

The folder is self-sufficient on Windows: it carries Espressif's esptool.exe
(the official build for Windows), so whoever gets it needs nothing else - no
Python, no installation, no network.  The exe is downloaded once into
tools/.cache/ and kept there; if it cannot be fetched, the bundle is still
made and the flashing script falls back to an esptool on the machine.

It runs under SCons too - it is a "post:" script of the four IDF
environments, so the target "make_bundle" exists and the bundle is made
with the build:

    pio run -e esp32p4_idf_rev3 -t make_bundle

It does not need to: the build directory is known from the environment's
name alone.
"""

import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import urllib.request
import zipfile

# The environments this script knows how to bundle.
#
#   chip         the name esptool knows the chip by
#   chip_label   how the chip is called in the notes
#   chip_line    the same, for the header of the notes
#   family       the chip's family - the second file of the sdkconfig chain
#   bootloader   where the chip's ROM looks for the second stage bootloader
#   no_stub      True when esptool's stub flasher cannot be used on the chip
#   rev          "rev3" or "old" for the two P4s, None for the other chips
#   script       the name of the flashing script in the bundle
#   coprocessor  True when the board has a Wi-Fi coprocessor of its own
#
# The bootloader offset is a property of the chip: it is where the chip's
# ROM looks for the second stage bootloader.  Three of the four look at
# 0x2000; the S3 looks at 0x0, so its bootloader goes there.
ENVS = {
    "esp32p4_idf": {
        "chip": "esp32p4",
        "chip_label": "ESP32-P4",
        "chip_line": "ESP32-P4 - the older chip, the one before the rev 3",
        "family": "esp32p4",
        "bootloader": 0x2000,
        "no_stub": False,
        "rev": "old",
        "script": "flash_p4.bat",
        "coprocessor": True,
    },
    "esp32p4_idf_rev3": {
        "chip": "esp32p4",
        "chip_label": "ESP32-P4 rev 3",
        "chip_line": 'ESP32-P4 rev 3 - the chip reports "revision v3.2"',
        "family": "esp32p4",
        "bootloader": 0x2000,
        "no_stub": False,
        "rev": "rev3",
        "script": "flash_p4_rev3.bat",
        "coprocessor": True,
    },
    "esp32s31_idf": {
        "chip": "esp32s31",
        "chip_label": "ESP32-S31",
        "chip_line": "ESP32-S31 - a P4-class chip with a radio of its own",
        "family": "esp32s31",
        "bootloader": 0x2000,
        "no_stub": True,
        "rev": None,
        "script": "flash_s31.bat",
        "coprocessor": False,
    },
    "esp32s3_idf": {
        "chip": "esp32s3",
        "chip_label": "ESP32-S3",
        "chip_line": "ESP32-S3 - an Xtensa dual core with a radio of its own",
        "family": "esp32s3",
        "bootloader": 0x0,
        "no_stub": False,
        "rev": None,
        "script": "flash_s3.bat",
        "coprocessor": False,
    },
}

# The templates the bundle's own text is written from.  They live in tools/,
# next to the other files the build makes.
FLASH_TEMPLATE = "flash_template.bat"
NOTES_TEMPLATE = "README-flash-template.txt"

# The official Espressif build of esptool for Windows.  It needs nothing
# else on the machine - that is the whole point of shipping it.
ESPTOOL_VERSION = "5.7.0"
ESPTOOL_URL = (
    "https://github.com/espressif/esptool/releases/download/"
    f"v{ESPTOOL_VERSION}/esptool-v{ESPTOOL_VERSION}-windows-amd64.zip"
)
ESPTOOL_SHA256 = "c97911246149141eab535b3a6dd5367cd3c16ba17098bce27ac6af780708c9e9"


def _paths():
    """Return (project_dir, env_name, build_dir, out_dir).

    Under SCons the environment knows all of it; standalone the environment's
    name is the first argument and the rest follows from the layout.
    """
    try:
        Import("env")  # noqa: F821  (injected by SCons)
    except Exception:
        env = None
    else:
        env = globals().get("env")

    if env is not None:
        project_dir = env.subst("$PROJECT_DIR")
        env_name = env.subst("$PIOENV")
        build_dir = env.subst("$BUILD_DIR")
        out_dir = os.path.join(project_dir, "build_output", "bundle-%s" % env_name)
        return project_dir, env_name, build_dir, out_dir

    if len(sys.argv) < 2:
        sys.exit(
            "usage: make_bundle.py <env> [folder]\n"
            "the environments it knows: %s" % ", ".join(sorted(ENVS))
        )
    project_dir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    env_name = sys.argv[1]
    build_dir = os.path.join(project_dir, ".pio", "build", env_name)
    out_dir = os.path.join(project_dir, "build_output", "bundle-%s" % env_name)
    if len(sys.argv) > 2:
        out_dir = sys.argv[2]
    return project_dir, env_name, build_dir, out_dir


def _conf(env_name):
    """The entry of the environment, or an error that says what there is."""
    if env_name not in ENVS:
        sys.exit(
            "make_bundle: %s is not an environment this script knows.\n"
            "the ones it knows: %s" % (env_name, ", ".join(sorted(ENVS)))
        )
    return ENVS[env_name]


def _sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def _git(project_dir, *args):
    try:
        return subprocess.check_output(
            ["git", "-C", project_dir] + list(args), text=True
        ).strip()
    except Exception:
        return "unknown"


# ---------------------------------------------------------------------------
# The offsets: where each image goes in the flash.
# ---------------------------------------------------------------------------


def _config(project_dir, env_name, family, key, default=None):
    """One value out of the environment's sdkconfig chain.

    The chain is the shared file, the chip's file, the environment's own
    file and the resolved sdkconfig - in that order, and the last one that
    has the value wins, which is how the IDF reads them too.
    """
    names = [
        "sdkconfig.defaults",
        "sdkconfig.%s.defaults" % family,
        "sdkconfig.%s.defaults" % env_name,
        "sdkconfig.%s" % env_name,
    ]
    value = default
    for name in names:
        path = os.path.join(project_dir, name)
        if not os.path.isfile(path):
            continue
        try:
            with open(path, encoding="utf-8", errors="replace") as f:
                lines = f.readlines()
        except OSError:
            continue
        for line in lines:
            line = line.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            name_, _, val = line.partition("=")
            if name_.strip() != key:
                continue
            value = val.strip().strip('"')
    return value


def _number(value, default=None):
    """A number out of a config value or a partition table offset."""
    if value is None:
        return default
    try:
        return int(str(value).strip(), 0)
    except (TypeError, ValueError):
        return default


def _offset(value):
    """An offset as the notes write it."""
    return "0x%x" % value if value < 0x1000 else "0x%04x" % value


def _partition_table(project_dir, env_name, family):
    """The partition table of the environment, and where it is written.

    The table is named in the sdkconfig, and the offset it is written at
    is there too.  The table says where the application and the OTA data
    partition live.
    """
    name = _config(
        project_dir, env_name, family, "CONFIG_PARTITION_TABLE_CUSTOM_FILENAME"
    ) or _config(project_dir, env_name, family, "CONFIG_PARTITION_TABLE_FILENAME")
    offset = _number(
        _config(project_dir, env_name, family, "CONFIG_PARTITION_TABLE_OFFSET"), 0x8000
    )
    if not name:
        return None, offset, {}

    path = os.path.join(project_dir, name.replace("/", os.sep))
    if not os.path.isfile(path):
        return None, offset, {}

    rows = {}
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            lines = f.readlines()
    except OSError:
        return path, offset, {}
    for line in lines:
        line = line.split("#")[0].strip()
        if not line:
            continue
        fields = [field.strip() for field in line.split(",")]
        if len(fields) < 4 or fields[0] in ("Name",):
            continue
        kind, subtype = fields[1], fields[2]
        at = _number(fields[3])
        if at is None:
            continue
        # The application is the first app slot (ota_0), and the OTA data
        # is the one row whose subtype is "ota".
        if kind == "app":
            rows.setdefault("app", at)
        if subtype == "ota":
            rows.setdefault("ota", at)
    return path, offset, rows


def _offsets(project_dir, env_name, conf):
    """Where each image goes in the flash.

    The bootloader goes where the chip's ROM looks for it, the partition
    table where the environment says it is, and the application and the
    OTA data where the partition table says they are.
    """
    family = conf["family"]
    bootloader = _number(
        _config(
            project_dir, env_name, family, "CONFIG_BOOTLOADER_OFFSET_IN_FLASH"
        ),
        conf["bootloader"],
    )
    _, part_offset, rows = _partition_table(project_dir, env_name, family)
    return {
        "bootloader": bootloader,
        "partitions": part_offset,
        # The OTA data partition is only there when the table has one; a
        # table without it has no ota_data_initial.bin to flash.
        "ota": rows.get("ota"),
        "app": rows.get("app"),
    }


# ---------------------------------------------------------------------------
# The templates.
# ---------------------------------------------------------------------------


def _render(text, values, keep=()):
    """Fill a template in.

    {{NAME}} is replaced by the value of NAME.  A block between the markers
    <<NAME>> and <<END>> is kept only when NAME is in keep - that is how
    the parts that only apply to one chip stay out of the other bundles.
    """
    out = []
    block = None
    buf = []
    ends_with_newline = text.endswith("\n")
    for line in text.splitlines():
        stripped = line.strip()
        if block is None:
            match = re.match(r"^(?:REM\s*)?<<([A-Z0-9_]+)>>$", stripped)
            if match:
                block = match.group(1)
                buf = []
                continue
            out.append(line)
        else:
            if re.match(r"^(?:REM\s*)?<<END>>$", stripped):
                if block in keep:
                    out.extend(buf)
                block = None
                buf = []
                continue
            buf.append(line)
    if block is not None:
        sys.exit("make_bundle: the template has an unclosed block: %s" % block)

    text = "\n".join(out)
    if ends_with_newline:
        text += "\n"
    for name, value in values.items():
        text = text.replace("{{%s}}" % name, value)
    return text


def _blocks(conf):
    """The blocks of the templates that belong in this environment's bundle."""
    keep = set()
    if conf["rev"] == "rev3":
        keep.update(("REV3", "STUB_REV3"))
    if conf["rev"] == "old":
        keep.add("OLD_P4")
    if conf["chip"] == "esp32s31":
        keep.update(("S31", "STUB_S31"))
    if not keep & {"STUB_REV3", "STUB_S31"}:
        keep.add("STUB_PLAIN")
    if not conf["no_stub"]:
        keep.add("STUB_RETRY")
    if conf["coprocessor"]:
        keep.add("COPROCESSOR")
    return keep


def _values(project_dir, env_name, conf, offsets):
    """The values that go into the templates."""
    version = "unknown"
    try:
        with open(os.path.join(project_dir, "package.json"), encoding="utf-8") as f:
            version = json.load(f)["version"]
    except Exception:
        pass

    bootloader = offsets["bootloader"]
    return {
        "CHIP": conf["chip"],
        "CHIP_LABEL": conf["chip_label"],
        "CHIP_LINE": conf["chip_line"],
        "SCRIPT_NAME": conf["script"],
        # The name in the list of files, padded so that the list lines up.
        "SCRIPT_LIST": conf["script"].ljust(25),
        "BOOT_OFFSET": _offset(bootloader),
        "PART_OFFSET": _offset(offsets["partitions"]),
        "OTA_OFFSET": _offset(offsets["ota"]) if offsets["ota"] is not None else "",
        "APP_OFFSET": _offset(offsets["app"]) if offsets["app"] is not None else "",
        # The stub flasher is a small program esptool puts into the chip's
        # RAM to do the writing.  It is the fast way, and it does not work
        # on every chip.
        "NO_STUB_FLAG": "--no-stub " if conf["no_stub"] else "",
        # The merged image starts with the bootloader, so on the chips that
        # want it at 0x2000 there is 8 KB of padding in front of it.
        "PAD_NOTE": "." if bootloader == 0x0 else ", not at 0x0.",
        "PAD_SENTENCE": "" if bootloader == 0x0 else "  The first 8 KB of it are padding.",
        # What the script does when the write fails.
        "RETRY_NOTE": (
            "The script writes without esptool's stub flasher, which is\n"
            "      slower but does not depend on the chip's RAM map.  If the\n"
            "      write fails, put the board in download mode again and run it\n"
            "      once more."
            if conf["no_stub"]
            else "The script already retries once without esptool's stub\n"
            "      flasher, which is slower but does not depend on the chip's\n"
            "      RAM map.  If that fails too, put the board in download mode\n"
            "      again and run it once more."
        ),
        "VERSION": version,
        "BUILD_DATE": _git(project_dir, "log", "-1", "--format=%cd", "--date=short"),
        "COMMIT": _git(project_dir, "rev-parse", "--short", "HEAD"),
        "ESPTOOL_VERSION": ESPTOOL_VERSION,
    }


def _template(project_dir, name):
    """The text of a template, or an error that says which one is missing."""
    path = os.path.join(project_dir, "tools", name)
    if not os.path.isfile(path):
        sys.exit("make_bundle: the template %s is not there" % path)
    with open(path, encoding="utf-8") as f:
        return f.read()


def _check_filled(text, what):
    """A placeholder that was not filled is an error, not a surprise."""
    left = [line for line in text.splitlines() if "{{" in line]
    if left:
        sys.exit(
            "make_bundle: unfilled placeholders in %s:\n  %s"
            % (what, "\n  ".join(left))
        )


# ---------------------------------------------------------------------------
# The esptool.
# ---------------------------------------------------------------------------


def _fetch_esptool(project_dir, out_dir):
    """Put Espressif's esptool.exe into the bundle.

    It is downloaded once into tools/.cache/ and kept there.  If it cannot be
    fetched, the bundle is still made - the flashing script then looks for an
    esptool on the machine instead.
    """
    cache = os.path.join(project_dir, "tools", ".cache")
    os.makedirs(cache, exist_ok=True)
    zip_path = os.path.join(cache, f"esptool-v{ESPTOOL_VERSION}-windows-amd64.zip")
    unpacked = os.path.join(cache, "esptool")

    try:
        if not os.path.isfile(zip_path):
            print("Downloading esptool %s ..." % ESPTOOL_VERSION)
            urllib.request.urlretrieve(ESPTOOL_URL, zip_path)
        if _sha256(zip_path) != ESPTOOL_SHA256:
            print("The esptool zip is not the one we pinned - skipping it")
            return
        exe = os.path.join(unpacked, "esptool.exe")
        if not os.path.isfile(exe):
            os.makedirs(unpacked, exist_ok=True)
            with zipfile.ZipFile(zip_path) as z:
                for member in z.namelist():
                    name = os.path.basename(member)
                    if name in ("esptool.exe", "LICENSE"):
                        with z.open(member) as src, open(
                            os.path.join(unpacked, name), "wb"
                        ) as dst:
                            shutil.copyfileobj(src, dst)
        shutil.copyfile(exe, os.path.join(out_dir, "esptool.exe"))
        shutil.copyfile(
            os.path.join(unpacked, "LICENSE"),
            os.path.join(out_dir, "esptool-LICENSE.txt"),
        )
        print("esptool.exe (%d bytes)" % os.path.getsize(exe))
    except Exception as exc:
        print("No esptool.exe in the bundle: %s" % exc)
        print("The flashing script will use an esptool on the machine instead.")


# ---------------------------------------------------------------------------
# The bundle.
# ---------------------------------------------------------------------------


def _crlf(path):
    """cmd.exe is happiest with CRLF line endings, and Notepad shows a plain
    text file the way it should with them too."""
    with open(path, "rb") as f:
        data = f.read().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    with open(path, "wb") as f:
        f.write(data)


def _coprocessor(project_dir):
    """The coprocessor's firmware, if the build made one.

    The P4 reaches its Wi-Fi through a coprocessor on the board, and the
    coprocessor's own firmware is built along with the P4's (see
    pio-scripts/build_cp_firmware.py).  It is not part of the flash - the
    bundle does not write it - but it travels with the bundle, for the
    case where the coprocessor on the board is older than the firmware
    that goes with it.
    """
    folder = os.path.join(project_dir, "build_output", "firmware")
    if not os.path.isdir(folder):
        return None
    names = [
        name
        for name in os.listdir(folder)
        if name.startswith("network_adapter") and name.endswith(".bin")
    ]
    if not names:
        return None
    # The newest one: the versions are in the name, but the build is what
    # decides which one is the current one.
    name = max(names, key=lambda n: os.path.getmtime(os.path.join(folder, n)))
    return os.path.join(folder, name)


def build_bundle(project_dir, env_name, build_dir, out_dir):
    conf = _conf(env_name)
    offsets = _offsets(project_dir, env_name, conf)

    if not os.path.isdir(build_dir):
        sys.exit(
            "make_bundle: there is no build directory for %s (%s).\n"
            "Build it first: pio run -e %s" % (env_name, build_dir, env_name)
        )

    # Start from an empty folder: a file left over from an earlier bundle
    # would otherwise ship again, and the checksums would cover it too.
    if os.path.isdir(out_dir):
        shutil.rmtree(out_dir)
    os.makedirs(out_dir, exist_ok=True)

    images = [("bootloader.bin", offsets["bootloader"])]
    images.append(("partitions.bin", offsets["partitions"]))
    if offsets["ota"] is not None:
        images.append(("ota_data_initial.bin", offsets["ota"]))
    if offsets["app"] is not None:
        images.append(("firmware.bin", offsets["app"]))

    missing = []
    for name, offset in images:
        src = os.path.join(build_dir, name)
        if not os.path.isfile(src):
            print("missing: %s" % src)
            missing.append(name)
            continue
        shutil.copyfile(src, os.path.join(out_dir, name))
        print("%-24s -> 0x%06x  (%d bytes)" % (name, offset, os.path.getsize(src)))

    factory = os.path.join(build_dir, "firmware.factory.bin")
    if os.path.isfile(factory):
        shutil.copyfile(factory, os.path.join(out_dir, "firmware.factory.bin"))
        print("%-24s -> 0x%06x  (%d bytes)" % ("firmware.factory.bin", 0, os.path.getsize(factory)))
    else:
        print("missing: %s" % factory)
        missing.append("firmware.factory.bin")

    # The coprocessor's firmware travels with the bundle, but is not
    # flashed by it.
    coprocessor = None
    if conf["coprocessor"]:
        coprocessor = _coprocessor(project_dir)
        if coprocessor:
            shutil.copyfile(
                coprocessor, os.path.join(out_dir, os.path.basename(coprocessor))
            )
            print(
                "%-24s (not flashed - the board pushes it to the coprocessor)"
                % os.path.basename(coprocessor)
            )
        else:
            print(
                "No coprocessor firmware in the bundle: none was built.\n"
                "Build it with: pio run -e %s -t build_cp_firmware" % env_name
            )

    values = _values(project_dir, env_name, conf, offsets)
    keep = _blocks(conf)

    # The flashing script.
    script = _render(_template(project_dir, FLASH_TEMPLATE), values, keep)
    _check_filled(script, FLASH_TEMPLATE)
    script_path = os.path.join(out_dir, conf["script"])
    with open(script_path, "w", encoding="utf-8", newline="") as f:
        f.write(script)
    print("%s written" % conf["script"])

    # The notes.
    notes = _render(_template(project_dir, NOTES_TEMPLATE), values, keep)
    _check_filled(notes, NOTES_TEMPLATE)
    with open(os.path.join(out_dir, "README.txt"), "w", encoding="utf-8", newline="") as f:
        f.write(notes)
    print("README.txt written")

    _fetch_esptool(project_dir, out_dir)

    for name in (conf["script"], "README.txt"):
        path = os.path.join(out_dir, name)
        if os.path.isfile(path):
            _crlf(path)

    # The checksums, so whoever gets the folder can tell the files are intact.
    sums = []
    for name in sorted(os.listdir(out_dir)):
        path = os.path.join(out_dir, name)
        if not os.path.isfile(path) or name == "SHA256SUMS.txt":
            continue
        sums.append("%s *%s" % (_sha256(path), name))
    with open(os.path.join(out_dir, "SHA256SUMS.txt"), "w") as f:
        f.write("\n".join(sums) + "\n")
    print("SHA256SUMS.txt written")

    # And a zip of it, because one file is easier to hand over than a folder.
    zip_path = os.path.join(os.path.dirname(out_dir), os.path.basename(out_dir) + ".zip")
    if os.path.isfile(zip_path):
        os.remove(zip_path)
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as z:
        for name in sorted(os.listdir(out_dir)):
            path = os.path.join(out_dir, name)
            if os.path.isfile(path):
                z.write(path, os.path.join(os.path.basename(out_dir), name))
    print("%s (%d bytes)" % (zip_path, os.path.getsize(zip_path)))

    if missing:
        print(
            "\nThe bundle is missing %s - the build did not make %s.\n"
            "The flashing script writes the merged image, so it still works."
            % (", ".join(missing), "it" if len(missing) == 1 else "them")
        )

    return out_dir


# Under SCons: the script is a "post:" one, so it runs after the platform's
# build script has been read.  It only adds the target - the bundle itself is
# made when the target is built, and the target depends on the firmware, so
# the images are there by then.
#
# Import() puts the environment into this script's scope and returns nothing,
# so it is called and not assigned: "env = Import("env")" would throw the
# environment away.
if __name__ == "__main__":
    env = None
else:
    try:
        Import("env")  # noqa: F821  (injected by SCons)
    except Exception as exc:  # noqa: BLE001
        print("make_bundle: the SCons environment did not come in: %r" % (exc,))
    env = globals().get("env")

if env is not None:
    _project_dir, _env_name, _build_dir, _out_dir = _paths()

    def _make_bundle(source, target, env):
        print("Building the bundle in %s" % _out_dir)
        build_bundle(_project_dir, _env_name, _build_dir, _out_dir)

    env.AddCustomTarget(
        "make_bundle",
        dependencies=["$BUILD_DIR/${PROGNAME}.bin"],
        actions=[_make_bundle],
        title="Bundle the flash files",
    )
elif __name__ == "__main__":
    _project_dir, _env_name, _build_dir, _out_dir = _paths()
    build_bundle(_project_dir, _env_name, _build_dir, _out_dir)
    print("\n%s" % _out_dir)
