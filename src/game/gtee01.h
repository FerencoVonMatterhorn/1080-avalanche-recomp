/* Addresses for 1080 Avalanche, GTEE01 revision 0. See docs/startup.md. */
#ifndef GAME_GTEE01_H
#define GAME_GTEE01_H

#define GTEE01_ENTRY 0x80003154u
#define GTEE01_TEXT_START 0x80003100u
#define GTEE01_TEXT_END 0x8018B740u
#define GTEE01_OS_REPORT 0x80136174u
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
