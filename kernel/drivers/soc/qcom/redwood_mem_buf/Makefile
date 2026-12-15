# SPDX-License-Identifier: GPL-2.0
ccflags-y += -I$(src)/include -I$(src)/mem_buf -I$(src)/heaps -I$(src)/include/uapi -I$(srctree)
ccflags-y += -DCONFIG_QCOM_MEM_BUF=1 -DCONFIG_QCOM_MEM_BUF_DEV=1 \
	-DCONFIG_QCOM_DMABUF_HEAPS=1 -DCONFIG_QCOM_DMABUF_HEAPS_SYSTEM=1 \
	-DCONFIG_QCOM_DMABUF_HEAPS_SYSTEM_UNCACHED=1 -DCONFIG_QCOM_DMABUF_HEAPS_SYSTEM_SECURE=1 \
	-DCONFIG_QCOM_DMABUF_HEAPS_CMA=1 -DCONFIG_QCOM_DMABUF_HEAPS_CARVEOUT=1 \
	-DCONFIG_QCOM_DMABUF_HEAPS_DEFERRED_FREE=1

obj-$(CONFIG_REDWOOD_MEM_BUF_BUILTIN) += \
	heaps/deferred-free-helper.o \
	mem_buf/mem-buf-dev.o mem_buf/mem-buf-ids.o mem_buf/mem_buf_dma_buf.o \
	mem_buf/mem-buf.o \
	heaps/qcom_dma_heap.o heaps/qcom_dt_parser.o heaps/qcom_sg_ops.o \
	heaps/qcom_system_heap.o heaps/qcom_dynamic_page_pool.o \
	heaps/qcom_secure_system_heap.o heaps/qcom_dma_heap_secure_utils.o \
	heaps/qcom_cma_heap.o heaps/qcom_carveout_heap.o \
	heaps/redwood_secure_buffer.o

# Real hyp_assign_table() only for the heaps (mem-buf lend path keeps the stub)
CFLAGS_heaps/redwood_secure_buffer.o += -DCONFIG_QCOM_SECURE_BUFFER=1
CFLAGS_heaps/qcom_dma_heap_secure_utils.o += -DCONFIG_QCOM_SECURE_BUFFER=1
CFLAGS_heaps/qcom_secure_system_heap.o += -DCONFIG_QCOM_SECURE_BUFFER=1
