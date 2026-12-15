KSRC ?= /home/rava/kernal/src/ack-6.18.39
KOUT ?= /home/rava/kernal/out/redwood-618.39-perf/kernel
all:
	$(MAKE) -C $(KSRC) O=$(KOUT) M=$(CURDIR) ARCH=arm64 LLVM=1 modules
clean:
	$(MAKE) -C $(KSRC) O=$(KOUT) M=$(CURDIR) ARCH=arm64 LLVM=1 clean
