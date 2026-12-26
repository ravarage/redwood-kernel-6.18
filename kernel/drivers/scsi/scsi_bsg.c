// SPDX-License-Identifier: GPL-2.0
#include <linux/bsg.h>
#include <scsi/scsi.h>
#include <scsi/scsi_ioctl.h>
#include <scsi/scsi_cmnd.h>
#include <scsi/scsi_device.h>
#include <scsi/sg.h>
#include <linux/slab.h>
#include <linux/unaligned.h>
#include "scsi_priv.h"

#define uptr64(val) ((void __user *)(uintptr_t)(val))

/*
 * Redwood TEE test guard (2026-11-20). With it on, SCSI BSG passthrough may only read: a small
 * allowlist of non-modifying commands, SECURITY PROTOCOL IN, and SECURITY PROTOCOL OUT for the UFS
 * RPMB protocol (0xEC) whose 512-byte frames all carry a read-type request (0x0002 read write
 * counter, 0x0004 authenticated data read, 0x0005 result read). Authenticated writes (0x0003),
 * key programming (0x0001), secure write protect config (0x0006) and anything else are refused,
 * so stock qseecomd/librpmb can serve TrustZone reads but the RPMB write counter never moves.
 * The checked frames are sent from a kernel copy (no change between check and send).
 */
static bool redwood_rpmb_readonly = true;
module_param(redwood_rpmb_readonly, bool, 0444);
MODULE_PARM_DESC(redwood_rpmb_readonly, "Redwood: SCSI BSG passthrough read-only, RPMB reads only");

/*
 * 2026-11-20 (owner OK 22:58, first full-Android boot on the real /data): a TEE app writes RPMB at the end of
 * boot. redwood_rpmb_allow_write=1 (cmdline only, 0444) additionally lets AUTHENTICATED DATA WRITE frames (0x0003)
 * through; key programming (0x0001), write-protect config (0x0006) and everything else stay refused, and the rest
 * of the guard (opcode allowlist, kernel copy) is unchanged. Every allowed write is logged.
 */
static bool redwood_rpmb_allow_write;
module_param(redwood_rpmb_allow_write, bool, 0444);
MODULE_PARM_DESC(redwood_rpmb_allow_write, "Redwood: with the RPMB guard on, also allow authenticated data writes (0x0003)");

static bool redwood_bsg_cmd_ok(const u8 *cdb)
{
	switch (cdb[0]) {
	case TEST_UNIT_READY: case REQUEST_SENSE: case INQUIRY: case MODE_SENSE:
	case MODE_SENSE_10: case READ_CAPACITY: case SERVICE_ACTION_IN_16:
	case REPORT_LUNS: case SECURITY_PROTOCOL_IN:
		return true;
	default:
		return false;
	}
}

static int redwood_rpmb_frames_ok(const u8 *buf, unsigned int len)
{
	unsigned int off;

	if (!len || len % 512)
		return -EINVAL;
	for (off = 0; off < len; off += 512) {
		u16 type = get_unaligned_be16(buf + off + 510);

		if (type == 0x0003 && redwood_rpmb_allow_write) {
			pr_info_ratelimited("redwood rpmb guard: ALLOWED authenticated data write (0x0003, %u bytes)\n", len);
			continue;
		}
		if (type != 0x0002 && type != 0x0004 && type != 0x0005) {
			pr_warn_ratelimited("redwood rpmb guard: refused RPMB request type 0x%04x (%u bytes)\n",
					    type, len);
			return -EPERM;
		}
	}
	return 0;
}

static int scsi_bsg_sg_io_fn(struct request_queue *q, struct sg_io_v4 *hdr,
		bool open_for_write, unsigned int timeout)
{
	struct scsi_cmnd *scmd;
	struct request *rq;
	struct bio *bio;
	void *kbuf = NULL;
	int ret, unmap_ret;

	if (hdr->protocol != BSG_PROTOCOL_SCSI  ||
	    hdr->subprotocol != BSG_SUB_PROTOCOL_SCSI_CMD)
		return -EINVAL;
	if (hdr->dout_xfer_len && hdr->din_xfer_len) {
		pr_warn_once("BIDI support in bsg has been removed.\n");
		return -EOPNOTSUPP;
	}

	rq = scsi_alloc_request(q, hdr->dout_xfer_len ?
				REQ_OP_DRV_OUT : REQ_OP_DRV_IN, 0);
	if (IS_ERR(rq))
		return PTR_ERR(rq);
	rq->timeout = timeout;

	scmd = blk_mq_rq_to_pdu(rq);
	scmd->cmd_len = hdr->request_len;
	if (scmd->cmd_len > sizeof(scmd->cmnd)) {
		ret = -EINVAL;
		goto out_put_request;
	}

	ret = -EFAULT;
	if (copy_from_user(scmd->cmnd, uptr64(hdr->request), scmd->cmd_len))
		goto out_put_request;
	ret = -EPERM;
	/* With the Redwood guard on, the strict allowlist below replaces scsi_cmd_allowed(): the
	 * redwood_block_scsi_passthrough switch in it refuses every command (it stays in force for
	 * SG_IO on block device nodes, where it protects the read-only block lock).
	 */
	if (!redwood_rpmb_readonly && !scsi_cmd_allowed(scmd->cmnd, open_for_write))
		goto out_put_request;

	if (redwood_rpmb_readonly) {
		if (scmd->cmnd[0] == SECURITY_PROTOCOL_OUT && scmd->cmd_len >= 2 &&
		    scmd->cmnd[1] == 0xEC && hdr->dout_xfer_len &&
		    hdr->dout_xfer_len <= SZ_64K) {
			kbuf = memdup_user(uptr64(hdr->dout_xferp), hdr->dout_xfer_len);
			if (IS_ERR(kbuf)) {
				ret = PTR_ERR(kbuf);
				kbuf = NULL;
				goto out_put_request;
			}
			ret = redwood_rpmb_frames_ok(kbuf, hdr->dout_xfer_len);
			if (ret)
				goto out_put_request;
		} else if (!redwood_bsg_cmd_ok(scmd->cmnd) || hdr->dout_xfer_len) {
			pr_warn_ratelimited("redwood rpmb guard: refused SCSI BSG opcode 0x%02x\n",
					    scmd->cmnd[0]);
			ret = -EPERM;
			goto out_put_request;
		}
	}

	ret = 0;
	if (kbuf) {
		ret = blk_rq_map_kern(rq, kbuf, hdr->dout_xfer_len, GFP_KERNEL);
	} else if (hdr->dout_xfer_len) {
		ret = blk_rq_map_user(rq->q, rq, NULL, uptr64(hdr->dout_xferp),
				hdr->dout_xfer_len, GFP_KERNEL);
	} else if (hdr->din_xfer_len) {
		ret = blk_rq_map_user(rq->q, rq, NULL, uptr64(hdr->din_xferp),
				hdr->din_xfer_len, GFP_KERNEL);
	}

	if (ret)
		goto out_put_request;

	bio = rq->bio;
	blk_execute_rq(rq, !(hdr->flags & BSG_FLAG_Q_AT_TAIL));

	/*
	 * fill in all the output members
	 */
	hdr->device_status = scmd->result & 0xff;
	hdr->transport_status = host_byte(scmd->result);
	hdr->driver_status = 0;
	if (scsi_status_is_check_condition(scmd->result))
		hdr->driver_status = DRIVER_SENSE;
	hdr->info = 0;
	if (hdr->device_status || hdr->transport_status || hdr->driver_status)
		hdr->info |= SG_INFO_CHECK;
	hdr->response_len = 0;

	if (scmd->sense_len && hdr->response) {
		int len = min_t(unsigned int, hdr->max_response_len,
				scmd->sense_len);

		if (copy_to_user(uptr64(hdr->response), scmd->sense_buffer,
				 len))
			ret = -EFAULT;
		else
			hdr->response_len = len;
	}

	if (rq_data_dir(rq) == READ)
		hdr->din_resid = scmd->resid_len;
	else
		hdr->dout_resid = scmd->resid_len;

	if (!kbuf) {
		unmap_ret = blk_rq_unmap_user(bio);
		if (!ret)
			ret = unmap_ret;
	}

out_put_request:
	blk_mq_free_request(rq);
	kfree(kbuf);
	return ret;
}

struct bsg_device *scsi_bsg_register_queue(struct scsi_device *sdev)
{
	return bsg_register_queue(sdev->request_queue, &sdev->sdev_gendev,
			dev_name(&sdev->sdev_gendev), scsi_bsg_sg_io_fn);
}
