# Theos build of the Metal probe (Linux or macOS). Third-party sources go to deps/ first:
#   git clone --depth 1 --branch vulkan-sdk-1.3.296.0 https://github.com/KhronosGroup/SPIRV-Cross.git deps/SPIRV-Cross
#   git clone --depth 1 --branch v1.10.0 https://github.com/lz4/lz4.git deps/lz4
#   make FINALPACKAGE=1 && ./make_ipa.sh <out_dir>
TARGET := iphone:clang:latest:14.0
ARCHS = arm64

include $(THEOS)/makefiles/common.mk

APPLICATION_NAME = VotVMetalProbe

SPVC = deps/SPIRV-Cross
VotVMetalProbe_FILES = main.mm probe_core.cpp deps/lz4/lib/lz4.c \
	$(SPVC)/spirv_cross.cpp $(SPVC)/spirv_parser.cpp $(SPVC)/spirv_cross_parsed_ir.cpp \
	$(SPVC)/spirv_cfg.cpp $(SPVC)/spirv_glsl.cpp $(SPVC)/spirv_msl.cpp
VotVMetalProbe_FRAMEWORKS = UIKit Foundation Metal UniformTypeIdentifiers
VotVMetalProbe_CFLAGS = -fobjc-arc -I$(SPVC) -Ideps/lz4/lib -O2 -Wno-error -Wno-deprecated-declarations -Wno-unused-variable -Wno-unused-function
VotVMetalProbe_CCFLAGS = -std=c++17 -fexceptions

include $(THEOS_MAKE_PATH)/application.mk
