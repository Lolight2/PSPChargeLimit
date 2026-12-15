TARGET = gochargelimit
OBJS = main.o charge_logic.o

BUILD_PRX = 1
PRX_EXPORTS = exports.exp
USE_KERNEL_LIBS = 1
USE_KERNEL_LIBC = 1
PSP_FW_VERSION = 660

CFLAGS = -Os -G0 -Wall -Wextra -Werror -D_PSP_FW_VERSION=660
CXXFLAGS = $(CFLAGS)
ASFLAGS = $(CFLAGS)
LIBS = -lpspsystemctrl_kernel -lpsppower_driver -lpsprtc_driver -lgcc

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
