/* Addresses for 1080 Avalanche, GTEE01 revision 0. See docs/startup.md. */
#ifndef GAME_GTEE01_H
#define GAME_GTEE01_H

#define GTEE01_ENTRY 0x80003154u
#define GTEE01_TEXT_START 0x80003100u
#define GTEE01_TEXT_END 0x8018B740u
/* A soft reset loads the disc's apploader here and jumps to it. */
#define GTEE01_APPLOADER 0x81300000u
#define GTEE01_OS_REPORT 0x80136174u
#define GTEE01_HALT 0x801334CCu /* PPCHalt, an endless loop after a fatal error */
/* GXSetDrawSync, GXReadDrawSync and GXSetDrawDone, in this order. */
#define GTEE01_DRAW_SYNC 0x80155788u
#define GTEE01_DRAW_SYNC_SIZE 0x158u
/* 448/480. Only the race cameras' aspect ratio is made from it. */
#define GTEE01_ASPECT_FACTOR 0x802E2928u
/* SelectThread waits here, interrupts on, while no thread can run: it reads
 * the word at r13 + GTEE01_RUN_QUEUE_BITS until it is not zero. */
#define GTEE01_IDLE_LOOP 0x8013A5D4u
#define GTEE01_RUN_QUEUE_BITS (-22848)

/* OSInit copies this stub to each exception vector and patches the li r3. */
#define GTEE01_VECTOR_STUB 0x80133F04u
#define GTEE01_VECTOR_STUB_END 0x80133F9Cu
#define GTEE01_VECTOR_STUB_NUMBER 0x80133F6Cu
#define GTEE01_DEFAULT_EXCEPTION_HANDLER 0x80133FA0u
/* Copied to the system call vector: toggles HID0 to flush the cache, then rfi. */
#define GTEE01_SYSTEM_CALL_STUB 0x80139F58u
#define GTEE01_SYSTEM_CALL_STUB_END 0x80139F74u

#endif
