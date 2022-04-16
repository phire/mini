
#include "thread.h"
#include "channel.h"
#include "irq.h"

#define SENDER_INFO_ASYNC 1
#define SENDER_INFO_BLOCKING 2
#define SENDER_DONE 0xffffffff

extern thread_t* active_thread;

void advance_queue(chan_t* chan, struct sender_info* head) {
    struct sender_info* next = head->next;

    if (next) {
        // If next is async, copy into our async node and unblock it's thread early
        if (next->flags & SENDER_INFO_ASYNC) {
            chan->async_node.data = next->data;
            chan->async_node.next = next->next;
            next->flags = SENDER_DONE;
            next = &chan->async_node;
            thread_unblock(chan->queue->blocked_thread);
        }
    }
    chan->queue = next;
}

void* chan_recv(chan_t* chan) {
    // Loop until something exists
    disable_interrupts();
    while (chan->queue == NULL) {
        chan->recv_thread = active_thread;
        yield(YIELD_BLOCK);
        // Yield enabled interrupts, so disable them again
        disable_interrupts();
    }
    chan->recv_thread = NULL;

    void* msg = chan->queue->data;

    chan->queue->flags = SENDER_DONE;
    if (chan->queue->blocked_thread)
        thread_unblock(chan->queue->blocked_thread);

    advance_queue(chan, chan->queue);

    enable_interrupts();

    return msg;
}

u32 chan_check_recv(chan_t* chan, void** msg_ptr) {
    if (!chan->queue)
        return 0;

    if (msg_ptr) {
        *msg_ptr = chan_recv(chan);
    } else {
        chan_recv(chan);
    }
    return 1;
}

void atomic_append_queue(chan_t* chan, struct sender_info* info) {
    disable_interrupts();
    if (chan->queue == NULL) {
        chan->queue = info;
    } else {
        struct sender_info* node = chan->queue;
        while (node->next != NULL) {
            node = node->next;
        }
        node->next = info;
    }

    if (chan->recv_thread) {
        // yielding enables interrupts
        yield_to(chan->recv_thread);
    }
    enable_interrupts();
}

void chan_send(chan_t* chan, void* msg) {
    struct sender_info info = {
        .flags = SENDER_INFO_BLOCKING,
        .blocked_thread = active_thread,
        .data = msg,
        .next = NULL
    };

    atomic_append_queue(chan, &info);

    while (info.flags != SENDER_DONE) {
        yield(YIELD_BLOCK);
    }
}

u32 atomic_async_queue(chan_t* chan, struct sender_info* info) {
    disable_interrupts();
    if (chan->queue != NULL) {
        atomic_append_queue(chan, info);
        // atomic_append_queue enables interrupts
        return 0;
    }

    // If the queue is empty, we know the async_node is free for us to use
    chan->async_node.data = info->data;
    chan->async_node.next = NULL;
    chan->queue = &chan->async_node;

    if (chan->recv_thread) {
        thread_unblock(chan->recv_thread);
    }

    enable_interrupts();

    return 1;
}

void chan_async_send(chan_t* chan, void* msg) {
    struct sender_info info = {
        .flags = SENDER_INFO_ASYNC,
        .blocked_thread = active_thread,
        .data = msg,
        .next = NULL
    };

    if (atomic_async_queue(chan, &info)) {
        return;
    }

    while (info.flags != SENDER_DONE) {
        yield(YIELD_CONTINUE);
    }
}