#ifndef YUTI_PIPE_H
#define YUTI_PIPE_H

#include <stdbool.h>
#include <stdint.h>

/* A zeroed pipe belongs to one launch. Only the scheduler touches it.
 * PIPE_WAIT tells the scheduler to save a frame and run its peer.
 * PIPE_END maps to UINT64_MAX at the syscall boundary. */
enum { PIPE_END = -1, PIPE_WAIT = -2, PIPE_BYTES = 64 };
struct byte_pipe {
    uint8_t data[PIPE_BYTES];
    unsigned head, count;
};

/* Only the peer's state matters here. A missing reader ends sends at
 * once. After the writer closes, the reader can still drain queued bytes. */
int pipe_send(struct byte_pipe *pipe, uint64_t value, bool reader_closed);
int pipe_receive(struct byte_pipe *pipe, bool writer_closed);

#endif
