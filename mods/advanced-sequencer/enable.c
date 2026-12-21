/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Advanced Sequencer: engine enable and transport key subscriptions. */
#include <stdint.h>

#include "asq-blocks.h"

extern void core_playhead_enable(int on);
extern void core_playhead_engine_enable(int on);
extern void core_playhead_storage_enable(int on);
extern void core_playhead_stop(void);
extern void core_playhead_play(void);
extern void core_playhead_transport_tick(void);
extern void core_playhead_gc_locks(void);
extern void core_playhead_boot_init(void);
extern const core_block_t core_playhead_block;

#define KEYCODE ((int (*)(void *))0x40114984u)
#define KEYDOWN ((int (*)(void *))0x401149DCu)
#define KEY_STOP 21
#define KEY_PLAY 20

static uint8_t s_brought_up;

static void asq_bring_up(void)
{
    if (s_brought_up)
        return;
    core_blocks_register(&core_playhead_block);
    core_playhead_enable(1);
    core_playhead_engine_enable(1);
    core_playhead_storage_enable(1);
    core_playhead_boot_init();
    s_brought_up = 1;
}

/* TELOS calls this from the boot link, after the companion's sites are in
 * place and before the UI task exists. */
__attribute__((used)) static void drive_init(void)
{
    asq_bring_up();
}

void asq_enable_tick(void *ctrl)
{
    (void)ctrl;
    asq_bring_up();
    core_playhead_transport_tick();
    core_playhead_gc_locks();
}

int asq_enable_key(void *brain, void *event)
{
    (void)brain;
    asq_bring_up();
    if (event && KEYDOWN(event)) {
        int code = KEYCODE(event);

        if (code == KEY_STOP)
            core_playhead_stop();
        else if (code == KEY_PLAY)
            core_playhead_play();
    }
    return 0;
}
