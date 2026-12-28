#include <assert.h>
#include <stdio.h>
#include <yuti/pipe.h>

int main(void) {
    struct byte_pipe p = {0};
    assert(pipe_receive(&p,false) == PIPE_WAIT);
    assert(pipe_send(&p,256,false) == PIPE_END);
    assert(pipe_send(&p,UINT64_MAX,false) == PIPE_END);
    assert(!p.count);
    for (unsigned i = 0; i < PIPE_BYTES; ++i)
        assert(pipe_send(&p,i,false) == 1);
    /* Drain enough for one pending send each time, including 0 and 255. */
    for (unsigned i = 0; i < 4096; ++i) {
        uint8_t byte = (i + PIPE_BYTES) & 255;
        assert(pipe_send(&p,byte,false) == PIPE_WAIT);
        assert(pipe_receive(&p,false) == (int)(i & 255));
        assert(pipe_send(&p,byte,false) == 1);
    }
    /* A closed reader stops sends immediately. Closing the writer still
     * lets a reader drain queued bytes before it gets end of file. */
    assert(pipe_send(&p,0,true) == PIPE_END);
    for (int i = 0; i < PIPE_BYTES; ++i) assert(pipe_receive(&p,true) == i);
    assert(pipe_receive(&p,true) == PIPE_END);
    assert(!p.count && !p.head);
    for (unsigned i = 0; i < PIPE_BYTES; ++i) assert(!p.data[i]);
    puts("PASS pipe empty, full, wrap, invalid byte, closed reader and buffered EOF");
}
