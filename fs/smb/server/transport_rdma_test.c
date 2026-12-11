// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * KUnit tests for SMB Direct negotiation. Included from transport_rdma.c.
 */

#include <kunit/test.h>

static struct smb_direct_recvmsg *
alloc_negotiate_recvmsg(struct kunit *test, u32 preferred_send_size,
			u32 max_receive_size, u32 max_fragmented_size)
{
	struct smb_direct_recvmsg *recvmsg;
	struct smb_direct_negotiate_req *req;

	recvmsg = kunit_kzalloc(test, sizeof(*recvmsg) + sizeof(*req),
				GFP_KERNEL);
	KUNIT_ASSERT_NOT_NULL(test, recvmsg);
	recvmsg->type = SMB_DIRECT_MSG_NEGOTIATE_REQ;
	req = (struct smb_direct_negotiate_req *)recvmsg->packet;
	req->min_version = cpu_to_le16(0x0100);
	req->max_version = cpu_to_le16(0x0100);
	req->credits_requested = cpu_to_le16(255);
	req->preferred_send_size = cpu_to_le32(preferred_send_size);
	req->max_receive_size = cpu_to_le32(max_receive_size);
	req->max_fragmented_size = cpu_to_le32(max_fragmented_size);
	return recvmsg;
}

static void negotiate_rejects_bad_sizes(struct kunit *test)
{
	static const u32 bad[] = { 0xFFFFFFFF, 0x80000000, 0, 128 };
	struct smb_direct_recvmsg *recvmsg;
	int i;

	for (i = 0; i < ARRAY_SIZE(bad); i++) {
		recvmsg = alloc_negotiate_recvmsg(test, bad[i], 8192,
						  1024 * 1024);
		KUNIT_EXPECT_EQ_MSG(test, smb_direct_check_recvmsg(recvmsg),
				    -ECONNABORTED,
				    "preferred_send_size=0x%x", bad[i]);
	}

	recvmsg = alloc_negotiate_recvmsg(test, 1364, 0xFFFFFFFF, 1024 * 1024);
	KUNIT_EXPECT_EQ(test, smb_direct_check_recvmsg(recvmsg), -ECONNABORTED);
	recvmsg = alloc_negotiate_recvmsg(test, 1364, 8192, 128 * 1024);
	KUNIT_EXPECT_EQ(test, smb_direct_check_recvmsg(recvmsg), -ECONNABORTED);
	recvmsg = alloc_negotiate_recvmsg(test, 1364, 8192, 0xFFFFFFFF);
	KUNIT_EXPECT_EQ(test, smb_direct_check_recvmsg(recvmsg), 0);

	recvmsg = alloc_negotiate_recvmsg(test, 1364, 8192, 1024 * 1024);
	KUNIT_EXPECT_EQ(test, smb_direct_check_recvmsg(recvmsg), 0);
}

static void negotiate_sizes_never_grow_or_go_negative(struct kunit *test)
{
	struct smb_direct_transport *t;
	struct smb_direct_recvmsg *recvmsg;

	t = kunit_kzalloc(test, sizeof(*t), GFP_KERNEL);
	KUNIT_ASSERT_NOT_NULL(test, t);
	t->max_send_size = smb_direct_max_send_size;
	t->max_recv_size = smb_direct_max_receive_size;
	t->recv_credit_max = smb_direct_receive_credit_max;

	recvmsg = alloc_negotiate_recvmsg(test, 0xFFFFFFFF, 0xFFFFFFFF,
					  0xFFFFFFFF);
	smb_direct_apply_negotiate_req(t,
		(struct smb_direct_negotiate_req *)recvmsg->packet);

	KUNIT_EXPECT_EQ(test, t->max_recv_size, smb_direct_max_receive_size);
	KUNIT_EXPECT_EQ(test, t->max_send_size, smb_direct_max_send_size);
	KUNIT_EXPECT_EQ(test, t->max_fragmented_send_size, INT_MAX);
	KUNIT_EXPECT_GT(test, t->max_fragmented_recv_size, 0);
}

static void post_recv_rejects_length_over_buffer(struct kunit *test)
{
	struct smb_direct_transport *t;
	struct smb_direct_recvmsg *recvmsg;

	t = kunit_kzalloc(test, sizeof(*t), GFP_KERNEL);
	KUNIT_ASSERT_NOT_NULL(test, t);
	t->recvmsg_cache = kmem_cache_create("smb_direct_kunit_recv",
					     sizeof(*recvmsg) +
					     smb_direct_max_receive_size,
					     0, SLAB_HWCACHE_ALIGN, NULL);
	KUNIT_ASSERT_NOT_NULL(test, t->recvmsg_cache);
	recvmsg = kmem_cache_alloc(t->recvmsg_cache, GFP_KERNEL);
	KUNIT_ASSERT_NOT_NULL(test, recvmsg);

	t->max_recv_size = -1;
	KUNIT_EXPECT_EQ(test, smb_direct_post_recv(t, recvmsg), -EINVAL);
	t->max_recv_size = INT_MAX;
	KUNIT_EXPECT_EQ(test, smb_direct_post_recv(t, recvmsg), -EINVAL);
	t->max_recv_size = kmem_cache_size(t->recvmsg_cache) - sizeof(*recvmsg) + 1;
	KUNIT_EXPECT_EQ(test, smb_direct_post_recv(t, recvmsg), -EINVAL);

	kmem_cache_free(t->recvmsg_cache, recvmsg);
	kmem_cache_destroy(t->recvmsg_cache);
}

static struct kunit_case smb_direct_negotiate_cases[] = {
	KUNIT_CASE(negotiate_rejects_bad_sizes),
	KUNIT_CASE(negotiate_sizes_never_grow_or_go_negative),
	KUNIT_CASE(post_recv_rejects_length_over_buffer),
	{}
};

static struct kunit_suite smb_direct_negotiate_suite = {
	.name = "ksmbd_smb_direct_negotiate",
	.test_cases = smb_direct_negotiate_cases,
};
kunit_test_suite(smb_direct_negotiate_suite);
