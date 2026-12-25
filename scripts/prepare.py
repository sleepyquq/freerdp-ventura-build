"""Adapt the pinned upstream macOS bundler to this build's feature set.

prepare.py BUNDLER [candidate|baseline]
"""
from pathlib import Path
import re
import shlex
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
candidate = (sys.argv[2] if len(sys.argv) > 2 else "candidate") == "candidate"
repository = Path(__file__).resolve().parent.parent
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
    "-DCHANNEL_RDPECAM=ON",
    "-DCHANNEL_RDPECAM_CLIENT=ON",
    "-DWITH_RDPECAM_MOVIE=OFF",
    "-DWITH_RDPECAM_GSTREAMER=OFF",
    "-DWITH_MACAUDIO=ON",
    '-DOPENSSL_ROOT_DIR="$INSTALL"',
]
script = replace_once(script, "-DWITH_PLATFORM_SERVER=OFF", " \\\n  ".join(flags))
if candidate:
    clone = "https://github.com/libsdl-org/SDL.git\n"
    patches = sorted((repository / "scripts/patches/sdl").glob("*.patch"))
    commands = "".join(f"    git -C SDL apply {shlex.quote(str(patch))}\n" for patch in patches)
    script = replace_once(script, clone, f"{clone}{commands}")
    # Build and run the tests against the same dependencies, before the bundler moves them. The
    # tests need internal symbols, so the shipped libraries come from their own build.
    configure = re.search(r"^cmake -GNinja -Bfreerdp .*?(?=^\n?cmake --build freerdp$)", script,
                          flags=re.MULTILINE | re.DOTALL)
    if not configure:
        raise ValueError("Unexpected upstream configure command")
    tests = configure.group(0).rstrip().replace("-Bfreerdp ", "-Bfreerdp-tests ", 1)
    run = shlex.quote(str(repository / "tests/run.sh"))
    script = replace_once(
        script, "cmake --install freerdp\n",
        f'cmake --install freerdp\n\n{tests} \\\n  -DBUILD_TESTING=ON -DBUILD_TESTING_INTERNAL=ON\n'
        f'bash {run} "$BUILD/freerdp-tests" "$SCRIPT_PATH/.." "$INSTALL"\n')
path.write_text(script)

# Prefer hardware when available. Keep Apple's software fallback for unsupported streams.
codec = path.parent.parent / "libfreerdp/codec/h264_videotoolbox.m"
source = codec.read_text()
start = source.index("/* A NULL decoder specification")
end = source.index("CFRelease(attributes);", start)
source = source[:start] + """const void* key = kVTVideoDecoderSpecification_EnableHardwareAcceleratedVideoDecoder;
	const void* value = kCFBooleanTrue;
	CFDictionaryRef spec = CFDictionaryCreate(kCFAllocatorDefault, &key, &value, 1,
	                                           &kCFTypeDictionaryKeyCallBacks,
	                                           &kCFTypeDictionaryValueCallBacks);
	status = VTDecompressionSessionCreate(kCFAllocatorDefault, format, spec, attributes,
	                                      &callback, &sys->session);
	if (spec)
		CFRelease(spec);
	""" + source[end:]
codec.write_text(replace_once(source, 'WLOG_DEBUG, "VideoToolbox H.264 decoder:',
                              'WLOG_INFO, "VideoToolbox H.264 decoder:'))
