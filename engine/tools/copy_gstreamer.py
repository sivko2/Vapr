# Copies the runtime Servo needs into C:\servo\target\release: the GStreamer DLLs (mach's own lists),
# the GStreamer plugins (into lib) and ANGLE (libEGL.dll, libGLESv2.dll). Run with C:\servo\.venv\Scripts\python.exe.
import os, shutil, sys
sys.path.insert(0, r"C:\servo\python")
from servo import gstreamer
root = r"C:\servo\target\dependencies\gstreamer\1.0\msvc_x86_64"
out = r"C:\servo\target\release"
os.makedirs(os.path.join(out, "lib"), exist_ok=True)
missing = []
for dll in gstreamer.windows_dlls():
    src = os.path.join(root, "bin", dll)
    if os.path.exists(src): shutil.copy2(src, out)
    else: missing.append(dll)
for plugin in gstreamer.windows_plugins():
    src = os.path.join(root, "lib", "gstreamer-1.0", plugin)
    if os.path.exists(src): shutil.copy2(src, os.path.join(out, "lib"))
    else: missing.append(plugin)
print("dlls", len(gstreamer.windows_dlls()), "plugins", len(gstreamer.windows_plugins()), "missing", missing)

# ANGLE (OpenGL ES on Direct3D 11): surfman loads libEGL.dll and libGLESv2.dll at run time
import glob
angle = sorted(glob.glob(r"C:\servo\target\release\build\mozangle-*\out\libEGL.dll"), key=os.path.getmtime)
if angle:
    folder = os.path.dirname(angle[-1])
    for dll in ("libEGL.dll", "libGLESv2.dll"):
        shutil.copy2(os.path.join(folder, dll), out)
    print("angle", folder)
else:
    print("angle missing")
