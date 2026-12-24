//              ---- main.c ----
// this source code (making up part of the virtio-net driver)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// Network cards that a virtual machine has (qemu's -nic model=virtio)

#include "sys/os.h"
#include "stdlib.h"
#include "string.h"
#include "extra/threads.h"
#include "extra/diag.h"
#include "devmgr/devmgr.h"

#include "nic.h"

// Any of the packets that devmgr or net sends
union packet {
	devmgr_packet header; // (net's is the same)
	devmgr_driver_find_device device;
	devmgr_device_get_info info;
	devmgr_driver_engine_connect engine;
	net_ident ident;
	net_data data;
	u8 space[sizeof(net_data) + NET_MAX_PACKET];
};

static struct nic *nics = NULL;
static cap_id net_cap = { 0 }; // the engine that has us

static struct nic *find_nic(u32 id){
	struct nic *n = nics;
	while(n != NULL && n->v.id != id){
		n = n->next;
	}
	return n;
}

#define THREAD_STACK 0x4000

// Each one's interrupts have a thread
static void interrupts(void *param){
	struct nic *n = param;
	while(wait_irq(n->v.irq)){
		nic_interrupt(n);
	}
	printf("VIRTIO-NET: FAILURE, can't wait for IRQ %u\n", n->v.irq);
}

// devmgr has found us a device
static void device_found(u32 id){
	struct nic *n = calloc(1, sizeof(struct nic));
	if(n == NULL){
		printf("VIRTIO-NET: no memory\n");
		return;
	}
	n->next = nics;
	nics = n;
	virtio_find(&n->v, id);
}

// Tell net about one that works
static void tell_net(const struct nic *n){
	net_ident ni = {
		.header = { NET_IDENT_DEVICE, sizeof(ni) - sizeof(net_packet) },
		.drivid = n->v.id,
	};
	memcpy(ni.mac, n->mac, sizeof(ni.mac));
	if(!ipc_reply(net_cap, &ni, sizeof(ni), NULL, 0)){
		printf("VIRTIO-NET: couldn't talk to net\n");
	}
}

// net has us now
static void engine_connected(cap_id cap){
	net_cap = cap;
	for(const struct nic *n = nics; n != NULL; n = n->next){
		if(n->ready){
			tell_net(n);
		}
	}
}

static void got_info(const devmgr_device_get_info *ddgi){
	struct nic *n = find_nic(ddgi->Did);
	if(n == NULL || virtio_got_info(&n->v, ddgi) != virtio_ready || !nic_init(n)){
		return;
	}
	if(create_thread(interrupts, n, THREAD_STACK).id == 0){
		printf("VIRTIO-NET: FAILURE starting a thread\n");
		return;
	}
	n->ready = true;
	if(net_cap.id != 0){
		tell_net(n);
	}
}

// (Each nic has a thread that calls this)
void nic_new_packet(const struct nic *n, const void *data, size_t length){
	union {
		net_data nd;
		u8 space[sizeof(net_data) + NET_MAX_PACKET];
	} p;
	if(n->net_id == 0){
		return; // (net doesn't know about it yet)
	}
	p.nd = (net_data){
		.header = { NET_PACKET_RECV, sizeof(net_data) - sizeof(net_packet) + length },
		.id = n->net_id,
		.length = length,
	};
	memcpy(p.nd.data, data, length);
	if(!ipc_reply(net_cap, &p, sizeof(net_data) + length, NULL, 0)){
		printf("VIRTIO-NET: couldn't give net a packet\n");
	}
}

static void handle_net_message(const union packet *p, size_t size){
	if(size == sizeof(p->ident) && p->header.type == NET_IDENT_DEVICE){
		struct nic *n = find_nic(p->ident.drivid);
		if(n != NULL){
			n->net_id = p->ident.netid;
			printf("VIRTIO-NET: net's id for nic %u is %u\n", (unsigned)n->v.id, (unsigned)n->net_id);
		}
	}else if(size >= sizeof(p->data) && p->header.type == NET_PACKET_SEND && p->data.length <= size - sizeof(p->data)){
		struct nic *n = find_nic(p->data.id);
		if(n != NULL && n->ready){
			nic_send_packet(n, p->data.data, p->data.length);
		}
	}else{
		printf("VIRTIO-NET: not sure about 0x%x\n", (unsigned)p->header.type);
	}
}

int main(void){
	// (the first is for devices that have the old interface too)
	if(!devmgr_driv_init("VirtIO-net", "Ethernet", "Networking")
			|| !devmgr_driv_find_devices(VIRTIO_VENDOR, 0x1000)
			|| !devmgr_driv_find_devices(VIRTIO_VENDOR, 0x1041)){
		printf("VIRTIO-NET: FAILURE telling devmgr about us\n");
		return 1;
	}
	printf("VIRTIO-NET: started\n");
	while(1){
		static union packet p;
		cap_id from = { CAP_ALL };
		const size_t size = ipc_recv(&from, &p, sizeof(p), NULL, 0, true);
		const bool devmgr = (from.id == devmgr_get_cap().id);
		if(size < sizeof(p.header)){
			yield(); // (NPM's doesn't wait)
		}else if(devmgr && size == sizeof(p.device) && p.header.type == DEVMGR_DRIVER_FIND_DEVICE){
			device_found(p.device.Did);
		}else if(devmgr && size == sizeof(p.info) && p.header.type == DEVMGR_DEVICE_GET_INFO){
			got_info(&p.info);
		}else if(devmgr && size == sizeof(p.engine) && p.header.type == DEVMGR_DRIVER_ENGINE_CONNECT){
			engine_connected(p.engine.cap);
		}else if(!devmgr && net_cap.id != 0 && from.id == net_cap.id){
			handle_net_message(&p, size);
		}else{
			printf("VIRTIO-NET: not handling 0x%x atm\n", (unsigned)p.header.type);
		}
	}
}
