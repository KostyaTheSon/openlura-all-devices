LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := openlura_vc4

LOCAL_SRC_FILES := \
    ../source/core/demo.cpp \
    ../source/core/font.cpp \
    ../source/core/lura.cpp \
    ../source/core/lura_render.cpp \
    ../source/core/tess.cpp \
    ../source/vc4/vc4_backend.cpp \
    ../source/vc4/vc4_tess.cpp \
    ../source/vc4/vc4_widget.cpp \
    ../source/vc4/main_android.cpp

LOCAL_C_INCLUDES := \
    $(LOCAL_PATH)/../source/core \
    $(LOCAL_PATH)/../source/vc4

LOCAL_ARM_MODE := thumb
LOCAL_CFLAGS := -std=c++11 -march=armv6j -mtune=arm1136jf-s -mfpu=vfp -mfloat-abi=softfp -O2 -ffast-math -DOPENLURA_VC4
LOCAL_LDLIBS := -llog -landroid -lEGL -lGLESv2 -ljnigraphics

LOCAL_STATIC_LIBRARIES := android_native_app_glue

include $(BUILD_SHARED_LIBRARY)

$(call import-module,android/native_app_glue)
