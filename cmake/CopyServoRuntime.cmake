# Copies the Servo engine's runtime next to Vapr.exe:
#  - every DLL of the Servo build folder (vapr_servo.dll, ANGLE's libEGL.dll and
#    libGLESv2.dll, the GStreamer libraries mach copied there),
#  - the GStreamer plugins (audio and video) into gstreamer-plugins.
#
# Parameters (-D):
#  SOURCE_DIR: Servo build folder (target/release).
#  TARGET_DIR: Folder of Vapr.exe.

# DLLs of the Servo build folder
file(GLOB _vapr_servo_dlls "${SOURCE_DIR}/*.dll")

foreach(_dll IN LISTS _vapr_servo_dlls)
    file(COPY "${_dll}" DESTINATION "${TARGET_DIR}")
endforeach()

# GStreamer plugins: mach puts them in lib/ of the build folder
if(EXISTS "${SOURCE_DIR}/lib")
    file(GLOB _vapr_gst_plugins "${SOURCE_DIR}/lib/*.dll")
    file(MAKE_DIRECTORY "${TARGET_DIR}/gstreamer-plugins")

    foreach(_plugin IN LISTS _vapr_gst_plugins)
        file(COPY "${_plugin}" DESTINATION "${TARGET_DIR}/gstreamer-plugins")
    endforeach()
endif()
