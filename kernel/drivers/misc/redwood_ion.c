// SPDX-License-Identifier: GPL-2.0-only
/*
 * /dev/ion for the Qualcomm gralloc of the ROM, whose libion only speaks the
 * ION ABI of Linux 5.4. Allocations come from the dma-buf system heaps and the
 * fd returned is an ordinary dma-buf. Secure allocations go to the secure heap
 * of their content-protection class.
 *
 * Only the calls that ABI uses are here: ALLOC, HEAP_QUERY and ABI_VERSION.
 * FREE returns -ENOTTY, which makes libion take its fd-based path.
 */
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/errno.h>
#include <linux/fcntl.h>
#include <linux/file.h>
#include <linux/fs.h>
#include <linux/ioctl.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/uaccess.h>

#define ION_FLAG_CACHED		1U
#define ION_FLAG_SECURE		(1U << 31)
#define ION_FLAG_CP_BITSTREAM	(1U << 18)
#define ION_FLAG_CP_PIXEL	(1U << 19)
#define ION_FLAG_CP_NON_PIXEL	(1U << 20)
#define ION_QSEE_TA_HEAP_MASK	(1U << 1)
#define ION_QSEE_HEAP_MASK	(1U << 7)
#define ION_SYSTEM_HEAP_BIT	25

struct ion_allocation_data {
	__u64 len;
	__u32 heap_id_mask;
	__u32 flags;
	__u32 fd;
	__u32 unused;
};

struct ion_heap_data {
	char name[32];
	__u32 type;
	__u32 heap_id;
	__u32 reserved0;
	__u32 reserved1;
	__u32 reserved2;
};

struct ion_heap_query {
	__u32 cnt;
	__u32 reserved0;
	__u64 heaps;
	__u32 reserved1;
	__u32 reserved2;
};

#define ION_IOC_MAGIC		'I'
#define ION_IOC_ALLOC		_IOWR(ION_IOC_MAGIC, 0, struct ion_allocation_data)
#define ION_IOC_HEAP_QUERY	_IOWR(ION_IOC_MAGIC, 8, struct ion_heap_query)
#define ION_IOC_ABI_VERSION	_IOR(ION_IOC_MAGIC, 9, __u32)

/*
 * Look a heap up once and keep that one reference: heaps are never removed.
 * A heap that is not there yet is looked up again on the next call.
 */
static struct dma_heap *rw_ion_cached_heap(struct dma_heap **slot, const char *name)
{
	struct dma_heap *old, *heap = READ_ONCE(*slot);

	if (heap)
		return heap;
	heap = dma_heap_find(name);
	if (!heap)
		return NULL;
	old = cmpxchg(slot, NULL, heap);
	if (old) {
		dma_heap_put(heap);
		return old;
	}
	return heap;
}

static struct dma_heap *rw_ion_heap(bool cached)
{
	static struct dma_heap *heaps[2];
	struct dma_heap *h = NULL;

	if (!cached)
		h = rw_ion_cached_heap(&heaps[0], "system-uncached");
	return h ?: rw_ion_cached_heap(&heaps[1], "system");
}

/*
 * Secure video (Widevine L1): the 5.4 ABI names the protection class in the flags. Each class has
 * a qcom secure system heap that assigns the pages to its content-protection VMID and reports
 * ION_FLAG_SECURE | class through dma_buf_get_flags(), which msm-vidc checks on import.
 */
static struct dma_heap *rw_ion_secure_heap(u32 heap_id_mask, u32 flags)
{
	static const char * const names[] = {
		"qcom,secure-bitstream", "qcom,secure-pixel", "qcom,secure-non-pixel",
	};
	static struct dma_heap *heaps[ARRAY_SIZE(names)];
	u32 cp = flags & (ION_FLAG_CP_BITSTREAM | ION_FLAG_CP_PIXEL | ION_FLAG_CP_NON_PIXEL);
	struct dma_heap *heap = NULL;
	int i;

	switch (cp) {
	case ION_FLAG_CP_BITSTREAM:
		i = 0;
		break;
	case ION_FLAG_CP_PIXEL:
		i = 1;
		break;
	case ION_FLAG_CP_NON_PIXEL:
		i = 2;
		break;
	default:
		i = -1;
	}
	if (i >= 0)
		heap = rw_ion_cached_heap(&heaps[i], names[i]);
	pr_info_ratelimited("redwood_ion: secure alloc heap_mask=%#x flags=%#x -> %s\n",
			    heap_id_mask, flags, heap ? names[i] : "refused");
	if (!heap)
		return ERR_PTR(i >= 0 ? -ENODEV : -EINVAL);
	return heap;
}

static long rw_ion_alloc(struct ion_allocation_data __user *arg)
{
	static struct dma_heap *qsee_ta_heap, *qsee_heap;
	struct ion_allocation_data data;
	struct dma_heap *heap;
	struct dma_buf *buf;
	int fd;

	if (copy_from_user(&data, arg, sizeof(data)))
		return -EFAULT;
	/* PAGE_ALIGN() of a length near U64_MAX wraps to 0 */
	if (!data.len || data.len > SIZE_MAX - PAGE_SIZE)
		return -EINVAL;
	if (data.flags & ION_FLAG_SECURE) {
		heap = rw_ion_secure_heap(data.heap_id_mask, data.flags);
		if (IS_ERR(heap))
			return PTR_ERR(heap);
	} else if (data.heap_id_mask == ION_QSEE_TA_HEAP_MASK)
		heap = rw_ion_cached_heap(&qsee_ta_heap, "qseecom-ta");
	else if (data.heap_id_mask == ION_QSEE_HEAP_MASK)
		heap = rw_ion_cached_heap(&qsee_heap, "qseecom");
	else
		heap = rw_ion_heap(data.flags & ION_FLAG_CACHED);
	if (!heap)
		return -ENODEV;
	buf = dma_heap_buffer_alloc(heap, PAGE_ALIGN(data.len), O_RDWR | O_CLOEXEC, 0);
	if (IS_ERR(buf))
		return PTR_ERR(buf);
	fd = get_unused_fd_flags(O_CLOEXEC);
	if (fd < 0) {
		dma_heap_buffer_free(buf);
		return fd;
	}
	if (put_user(fd, &arg->fd)) {
		put_unused_fd(fd);
		dma_heap_buffer_free(buf);
		return -EFAULT;
	}
	fd_install(fd, buf->file);
	return 0;
}

static long rw_ion_query(struct ion_heap_query __user *arg)
{
	struct ion_heap_query q;
	struct ion_heap_data h = { .heap_id = ION_SYSTEM_HEAP_BIT };

	if (copy_from_user(&q, arg, sizeof(q)))
		return -EFAULT;
	if (q.heaps && q.cnt) {
		strscpy(h.name, "system", sizeof(h.name));
		if (copy_to_user(u64_to_user_ptr(q.heaps), &h, sizeof(h)))
			return -EFAULT;
	}
	return put_user(1U, &arg->cnt);
}

static long rw_ion_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	switch (cmd) {
	case ION_IOC_ALLOC:
		return rw_ion_alloc((void __user *)arg);
	case ION_IOC_HEAP_QUERY:
		return rw_ion_query((void __user *)arg);
	case ION_IOC_ABI_VERSION:
		return put_user(1U, (__u32 __user *)arg);
	}
	return -ENOTTY;
}

static const struct file_operations rw_ion_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = rw_ion_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

static struct miscdevice rw_ion_dev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "ion",
	.fops = &rw_ion_fops,
	.mode = 0666,
};
module_misc_device(rw_ion_dev);

MODULE_DESCRIPTION("redwood: 5.4 ION ABI on dma-buf heaps");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS("DMA_BUF");
