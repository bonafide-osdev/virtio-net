//              ---- nic.h ----
// this source code (making up part of the virtio-net driver)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#ifndef virtio_net_nic_h
#define virtio_net_nic_h

#include "net/net.h"
#include "virtio/virtio.h"

struct nic {
	struct nic *next;
	virtio v; // (our id for it is devmgr's: v.id)
	u32 net_id; // and net's
	bool ready;
	u8 mac[6];
	// Each of a queue's descriptors has a buffer. (Only the thread for interrupts uses receive,
	// and only the main one uses send, so they don't need a lock)
	virtio_queue receive, send;
	struct buffer *receive_buffers, *send_buffers;
	u32 receive_physical, send_physical;
};

bool nic_init(struct nic *n); // (once v is ready)
void nic_interrupt(struct nic *n); // there could be packets
void nic_send_packet(struct nic *n, const void *data, size_t length);

// from main.c
void nic_new_packet(const struct nic *n, const void *data, size_t length); // give one to net

#endif
