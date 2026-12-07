#include <assert.h>
#include <stdio.h>
#include "connectivity_fsm.h"
int main(void) {
    connectivity_fsm_t f;
    connectivity_fsm_init(&f);
    assert(connectivity_fsm_state(&f)==CONNECTIVITY_LOCAL_ONLY);
    assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_START)==CONNECTIVITY_CONNECTING);
    assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_ASSOCIATED)==CONNECTIVITY_ASSOCIATED);
    assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_IP_READY)==CONNECTIVITY_ONLINE);
    for (int i=0;i<3;i++) {
        assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_DISCONNECTED)==CONNECTIVITY_LOCAL_ONLY);
        assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_DISCONNECTED)==CONNECTIVITY_LOCAL_ONLY);
        assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_ASSOCIATED)==CONNECTIVITY_ASSOCIATED);
        assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_IP_READY)==CONNECTIVITY_ONLINE);
    }
    assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_DISCONNECTED)==CONNECTIVITY_LOCAL_ONLY);
    assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_IP_READY)==CONNECTIVITY_ONLINE);
    assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_DISCONNECTED)==CONNECTIVITY_LOCAL_ONLY);
    assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_ASSOCIATED)==CONNECTIVITY_ASSOCIATED);
    assert(connectivity_fsm_handle(&f, CONNECTIVITY_EVENT_DISCONNECTED)==CONNECTIVITY_LOCAL_ONLY);
    puts("FSM: all assertions passed");
}
