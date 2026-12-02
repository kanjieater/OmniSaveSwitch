ifeq ($(strip $(DEVKITPRO)),)
$(error DEVKITPRO must identify the pinned SDK)
endif
include $(DEVKITPRO)/libnx/switch_rules

TARGET := omnisave-tls-validation
ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CXXFLAGS := $(ARCH) -std=c++17 -O2 -g -Wall -Wextra -Werror \
    -fno-rtti -fno-exceptions -ffunction-sections -D__SWITCH__ \
    -I../../sysmodule/include -I/opt/omnisave/curl/include \
    -isystem $(PORTLIBS)/include -isystem $(LIBNX)/include
LDFLAGS := $(ARCH) -specs=$(LIBNX)/switch.specs -Wl,--gc-sections \
    -Wl,--wrap=mbedtls_ssl_conf_authmode \
    -L/opt/omnisave/curl/lib -L$(PORTLIBS)/lib -L$(LIBNX)/lib
LIBS := -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -lnx

.PHONY: all clean
all: $(TARGET).nro
build:
	mkdir -p build
build/main.o: main.cpp | build
	$(CXX) $(CXXFLAGS) -c $< -o $@
build/tls.o: ../../sysmodule/source/tls.cpp ../../sysmodule/include/tls.h | build
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(TARGET).elf: build/main.o build/tls.o
	$(CXX) $(LDFLAGS) $^ $(LIBS) -o $@
$(TARGET).nacp:
	nacptool --create "OmniSave TLS Validation" "OmniSave" "0.1.0" $@
$(TARGET).nro: $(TARGET).elf $(TARGET).nacp
	elf2nro $< $@ --nacp=$(TARGET).nacp
clean:
	rm -rf build $(TARGET).elf $(TARGET).nacp $(TARGET).nro
