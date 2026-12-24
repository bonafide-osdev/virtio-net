//              ---- nic.c ----
// this source code (making up part of the virtio-net driver)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#include "stdio.h"
#include "string.h"
#include "extra/dma.h"

#include "nic.h"

#define FEATURE_MAC (1 << 5) // it knows its address

#define QUEUE_RECEIVE 0
#define QUEUE_SEND 1
#define BUFFERS 32 // for each

// What goes before each packet. It's for things that we don't ask for, so it's all 0
struct header {
	u8 flags;
	u8 gso_type;
	u16 header_length;
	u16 gso_size;
	u16 checksum_start;
	u16 checksum_offset;
	u16 buffers;
};

struct buffer {
	struct header header;
	u8 data[2048 - sizeof(struct header)]; // (more than NET_MAX_PACKET)
};
_Static_assert(sizeof(struct buffer) == 2048, "they shouldn't be over the edge of a page");

// A descriptor's buffer has the same number. (They're only used one at a time, so that's what
// the queue's ids are too)
static bool give_receive_buffer(struct nic *n){
	const virtio_buffer b = {
		n->receive_physical + n->receive.free_first * sizeof(struct buffer), sizeof(struct buffer), true
	};
	return virtio_queue_add(&n->receive, &b, 1) >= 0;
}

bool nic_init(struct nic *n){
	const u64 features = virtio_reset(&n->v, FEATURE_MAC);
	if(features == 0){
		return false;
	}
	if(!(features & FEATURE_MAC) || n->v.config_length < sizeof(n->mac)){
		printf("VIRTIO-NET: nic %u doesn't have a MAC\n", (unsigned)n->v.id);
		return false;
	}
	for(size_t i = 0; i < sizeof(n->mac); i++){
		n->mac[i] = n->v.config[i];
	}
	n->receive_buffers = dma_alloc(BUFFERS * sizeof(struct buffer), &n->receive_physical);
	n->send_buffers = dma_alloc(BUFFERS * sizeof(struct buffer), &n->send_physical);
	if(n->receive_buffers == NULL || n->send_buffers == NULL
	   || !virtio_queue_make(&n->v, &n->receive, QUEUE_RECEIVE, BUFFERS)
	   || !virtio_queue_make(&n->v, &n->send, QUEUE_SEND, BUFFERS)){
		printf("VIRTIO-NET: FAILURE getting memory for a nic\n");
		return false;
	}
	while(n->receive.free_count > 0 && give_receive_buffer(n)){}
	virtio_start(&n->v);
	virtio_queue_notify(&n->receive);
	printf("VIRTIO-NET: its MAC is %02x:%02x:%02x:%02x:%02x:%02x\n", n->mac[0], n->mac[1], n->mac[2], n->mac[3], n->mac[4], n->mac[5]);
	return true;
}

void nic_interrupt(struct nic *n){
	virtio_interrupted(&n->v); // (first, so that there's another for anything that comes after this)
	bool any = false;
	int id;
	u32 length;
	while((id = virtio_queue_take(&n->receive, &length)) >= 0){
		if(length > sizeof(struct header) && length - sizeof(struct header) <= NET_MAX_PACKET){
			nic_new_packet(n, n->receive_buffers[id].data, length - sizeof(struct header));
		}
		any |= give_receive_buffer(n);
	}
	if(any){
		virtio_queue_notify(&n->receive);
	}
}

void nic_send_packet(struct nic *n, const void *data, size_t length){
	while(virtio_queue_take(&n->send, NULL) >= 0){} // (it's sent these)
	if(length > NET_MAX_PACKET || n->send.free_count == 0){
		printf("VIRTIO-NET: couldn't send a packet\n");
		return;
	}
	const u16 i = n->send.free_first;
	memset(&n->send_buffers[i].header, 0, sizeof(struct header));
	memcpy(n->send_buffers[i].data, data, length);
	const virtio_buffer b = {
		n->send_physical + i * sizeof(struct buffer), sizeof(struct header) + length, false
	};
	if(virtio_queue_add(&n->send, &b, 1) >= 0){
		virtio_queue_notify(&n->send);
	}
}
