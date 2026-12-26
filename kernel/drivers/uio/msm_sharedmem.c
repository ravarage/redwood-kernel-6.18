// SPDX-License-Identifier: GPL-2.0-only
/*
 * UIO shared-memory region for the remote processor's NV storage (rmt_storage).
 *
 * 6.18 port of the stock Xiaomi/Qualcomm driver
 * (vajra-5.4/drivers/uio/msm_sharedmem/msm_sharedmem.c) so the ROM's
 * /vendor/bin/rmt_storage keeps working: it reads
 * /sys/class/uio/uio<N>/{version,maps/map0/addr,maps/map0/size} and mmaps
 * /dev/uio<N>.
 *
 * The stock driver allocated the region with dma_alloc_coherent() when the DT
 * reg address was 0 and then called hyp_assign_phys(). On 6.18 the sharing
 * goes through qcom_scm_assign_mem() like drivers/soc/qcom/rmtfs_mem.c:
 * the region is a no-map reserved-memory carveout assigned to HLOS + MSS_MSA.
 */

#define DRIVER_NAME "msm_sharedmem"
#define pr_fmt(fmt) DRIVER_NAME ": %s: " fmt, __func__

#include <linux/dma-mapping.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/sizes.h>
#include <linux/uio_driver.h>
#include <linux/firmware/qcom/qcom_scm.h>

#define CLIENT_ID_PROP "qcom,client-id"
#define MPSS_RMTS_CLIENT_ID 1

/* vajra-5.4/include/soc/qcom/secure_buffer.h: VMID_NAV = 0x2B */
#define QCOM_SCM_VMID_NAV 0x2B

static int uio_get_mem_index(struct uio_info *info, struct vm_area_struct *vma)
{
	if (vma->vm_pgoff >= MAX_UIO_MAPS)
		return -EINVAL;

	if (info->mem[vma->vm_pgoff].size == 0)
		return -EINVAL;

	return (int)vma->vm_pgoff;
}

static int sharedmem_mmap(struct uio_info *info, struct vm_area_struct *vma)
{
	int result;
	struct uio_mem *mem;
	int mem_index = uio_get_mem_index(info, vma);

	if (mem_index < 0) {
		pr_err("mem_index is invalid errno %d\n", mem_index);
		return mem_index;
	}

	mem = info->mem + mem_index;

	if (vma->vm_end - vma->vm_start > mem->size) {
		pr_err("vm_end[%lu] - vm_start[%lu] [%lu] > mem->size[%pa]\n",
		       vma->vm_end, vma->vm_start,
		       (vma->vm_end - vma->vm_start), &mem->size);
		return -EINVAL;
	}

	vma->vm_page_prot = pgprot_writecombine(vma->vm_page_prot);

	result = remap_pfn_range(vma,
				 vma->vm_start,
				 mem->addr >> PAGE_SHIFT,
				 vma->vm_end - vma->vm_start,
				 vma->vm_page_prot);
	if (result != 0)
		pr_err("mmap Failed with errno %d\n", result);

	return result;
}

/*
 * Share the region with the modem VM so rmt_storage's NV mirror is visible to
 * the MPSS. qcom,vm-nav-path (stock) additionally grants the NAV VM access.
 */
static int setup_shared_ram_perms(u32 client_id, phys_addr_t addr, u32 size,
				  bool vm_nav_path)
{
	struct qcom_scm_vmperm dest[3];
	u64 src = BIT(QCOM_SCM_VMID_HLOS);
	int ndest = 0;

	if (client_id != MPSS_RMTS_CLIENT_ID)
		return 0;

	dest[ndest].vmid = QCOM_SCM_VMID_HLOS;
	dest[ndest].perm = QCOM_SCM_PERM_RW;
	ndest++;
	dest[ndest].vmid = QCOM_SCM_VMID_MSS_MSA;
	dest[ndest].perm = QCOM_SCM_PERM_RW;
	ndest++;
	if (vm_nav_path) {
		dest[ndest].vmid = QCOM_SCM_VMID_NAV;
		dest[ndest].perm = QCOM_SCM_PERM_RW;
		ndest++;
	}

	return qcom_scm_assign_mem(addr, size, &src, dest, ndest);
}

static int msm_sharedmem_probe(struct platform_device *pdev)
{
	struct uio_info *info;
	struct resource *clnt_res;
	u32 client_id = ~0U;
	u32 shared_mem_size;
	phys_addr_t shared_mem_physical;
	void *shared_mem = NULL;
	bool guard_memory = false, vm_nav_path;
	int ret;

	if (!pdev->dev.of_node) {
		pr_err("Node not found\n");
		return -ENODEV;
	}

	clnt_res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!clnt_res) {
		pr_err("resource not found\n");
		return -ENODEV;
	}

	ret = of_property_read_u32(pdev->dev.of_node, CLIENT_ID_PROP, &client_id);
	if (ret) {
		client_id = ~0U;
		pr_warn("qcom,client-id property not found\n");
	}

	info = devm_kzalloc(&pdev->dev, sizeof(struct uio_info), GFP_KERNEL);
	if (!info)
		return -ENOMEM;

	shared_mem_size = resource_size(clnt_res);
	shared_mem_physical = clnt_res->start;

	if (shared_mem_size == 0) {
		pr_err("Shared memory size is zero\n");
		return -EINVAL;
	}

	if (shared_mem_physical == 0) {
		/* Stock dynamic path: reg = <0x0 size>. */
		u32 shared_mem_tot_sz;

		guard_memory = of_property_read_bool(pdev->dev.of_node,
						     "qcom,guard-memory");
		shared_mem_tot_sz = guard_memory ? shared_mem_size + SZ_8K :
				   shared_mem_size;

		shared_mem = dma_alloc_coherent(&pdev->dev, shared_mem_tot_sz,
						&shared_mem_physical, GFP_KERNEL);
		if (!shared_mem)
			return -ENOMEM;
		if (guard_memory)
			shared_mem_physical += SZ_4K;
	}

	vm_nav_path = of_property_read_bool(pdev->dev.of_node, "qcom,vm-nav-path");

	if (client_id == MPSS_RMTS_CLIENT_ID && !qcom_scm_is_available()) {
		ret = -EPROBE_DEFER;
		goto err_free;
	}

	ret = setup_shared_ram_perms(client_id, shared_mem_physical,
				     shared_mem_size, vm_nav_path);
	if (ret) {
		pr_err("assign memory failed IPA=0x%pa size=%u err=%d\n",
		       &shared_mem_physical, shared_mem_size, ret);
		goto err_free;
	}

	info->mmap = sharedmem_mmap;
	info->name = clnt_res->name;
	info->version = "1.0";
	info->mem[0].name = clnt_res->name;
	info->mem[0].addr = shared_mem_physical;
	info->mem[0].size = shared_mem_size;
	info->mem[0].memtype = UIO_MEM_PHYS;

	ret = uio_register_device(&pdev->dev, info);
	if (ret) {
		pr_err("uio register failed ret=%d\n", ret);
		goto err_unassign;
	}

	dev_set_drvdata(&pdev->dev, info);
	pr_info("Device created for client '%s' (IPA 0x%pa size 0x%x)\n",
		clnt_res->name, &shared_mem_physical, shared_mem_size);
	return 0;

err_unassign:
	if (client_id == MPSS_RMTS_CLIENT_ID) {
		struct qcom_scm_vmperm src_perm = {
			.vmid = QCOM_SCM_VMID_HLOS,
			.perm = QCOM_SCM_PERM_RW,
		};
		u64 src = BIT(QCOM_SCM_VMID_HLOS) | BIT(QCOM_SCM_VMID_MSS_MSA);

		if (vm_nav_path)
			src |= BIT(QCOM_SCM_VMID_NAV);

		/* still shared: leak it, the page allocator must not get it back */
		if (qcom_scm_assign_mem(shared_mem_physical, shared_mem_size,
					&src, &src_perm, 1))
			return ret;
	}
err_free:
	if (shared_mem)
		dma_free_coherent(&pdev->dev,
				  guard_memory ? shared_mem_size + SZ_8K :
				  shared_mem_size,
				  shared_mem,
				  guard_memory ? shared_mem_physical - SZ_4K :
				  shared_mem_physical);
	return ret;
}

static void msm_sharedmem_remove(struct platform_device *pdev)
{
	struct uio_info *info = dev_get_drvdata(&pdev->dev);

	uio_unregister_device(info);
}

static const struct of_device_id msm_sharedmem_of_match[] = {
	{ .compatible = "qcom,sharedmem-uio", },
	{ },
};
MODULE_DEVICE_TABLE(of, msm_sharedmem_of_match);

static struct platform_driver msm_sharedmem_driver = {
	.probe = msm_sharedmem_probe,
	.remove = msm_sharedmem_remove,
	.driver = {
		.name = DRIVER_NAME,
		.of_match_table = msm_sharedmem_of_match,
	},
};
module_platform_driver(msm_sharedmem_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("UIO shared memory (rmtfs) region for the modem");
