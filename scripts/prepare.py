"""Adapt the pinned upstream macOS bundler to this build's feature set."""
from pathlib import Path
import re
import sys


def replace_once(text: str, old: str, new: str) -> str:
    if text.count(old) != 1:
        raise ValueError(f"Expected one upstream match for {old!r}")
    return text.replace(old, new, 1)


def remove_block(text: str, pattern: str) -> str:
    result, count = re.subn(pattern, "", text, flags=re.MULTILINE | re.DOTALL)
    if count != 1:
        raise ValueError(f"Unexpected upstream build block: {pattern}")
    return result


path = Path(sys.argv[1])
script = path.read_text()
script = replace_once(script, "-b openssl-3.6.0 ", "-b openssl-3.6.5 ")
script = replace_once(script, "https://gitlab.xiph.org/xiph/opus.git", "https://github.com/xiph/opus.git")
# VideoToolbox is the H.264 decoder; don't bundle additional encoder libraries.
script = remove_block(script, r"^    git clone [^\n]*https://github\.com/cisco/openh264\.git\n")
script = remove_block(script, r"^    git clone [^\n]*https://github\.com/mstorsjo/fdk-aac\.git\n")
script = remove_block(script, r"^  cmake -GNinja -Bfdk-aac .*?^  cmake --install fdk-aac\n")
script = remove_block(script, r"^  meson setup --prefix=.*?^  ninja -C openh264 install\n")
script = replace_once(script, "-DWITH_OPENH264=ON", "-DWITH_OPENH264=OFF")
script = replace_once(script, "-DWITH_FDK_AAC=ON", "-DWITH_FDK_AAC=OFF")
script = replace_once(script, "no-asm no-tests", "no-tests")
script = replace_once(
    script,
    "cmake ninja autoconf automake aclocal autoheader glibtoolize lipo otool install_name_tool meson",
    "cmake ninja perl pkg-config lipo otool install_name_tool",
)
flags = [
    "-DWITH_PLATFORM_SERVER=OFF",
    "-DWITH_SERVER=OFF",
    "-DWITH_SERVER_INTERFACE=OFF",
    "-DWITH_CLIENT_MAC=OFF",
    "-DWITH_X11=OFF",
    "-DWITH_CLIENT_SDL3=ON",
    "-DWITH_RDPEUDP=ON",
    "-DWITH_APPLE_VIDEOTOOLBOX=ON",
    '-DOPENSSL_ROOT_DIR="$INSTALL"',
]
script = replace_once(script, "-DWITH_PLATFORM_SERVER=OFF", " \\\n  ".join(flags))
path.write_text(script)
