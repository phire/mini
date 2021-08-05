#pragma once

#include "thread.h"

// This struct lives on the stack of any thread that is blocked
struct sender_info {
    thread_t* blocked_thread;
    u32 flags;
    void* data;
    struct sender_info* next;
};

typedef struct {
    thread_t* recv_thread; // null if no thread is blocked on recv
    struct sender_info* queue; // head of list of blocked senders
    struct sender_info async_node;
} chan_t;

#define REGISTER_CHANNEL(name) \
    chan_t name = { \
        .recv_thread = NULL, \
        .queue = NULL, \
        .async_node = { \
            .blocked_thread = NULL, \
            .flags = 0, \
            .data = NULL, \
            .next = NULL \
        } \
    }

// Will block until data is sent to channel from another thread.
void* chan_recv(chan_t* chan);

// Doens't block, returns 0 if channel is empty.
// Otherwise returns 1 and writes message to msg_ptr.
// If msg_ptr is null, the contents of the message will be discarded
u32 chan_check_recv(chan_t* chan, void** msg_ptr);

// Will send data to another thread, blocks until thread reads message out of channel
void chan_send(chan_t* chan, void* msg);

// Will send data to another thread, only blocks until channel is empty
void chan_async_send(chan_t* chan, void* msg);
