/* Addresses for 1080 Avalanche, GTEE01 revision 0. See docs/startup.md. */
#ifndef GAME_GTEE01_H
#define GAME_GTEE01_H

#define GTEE01_ENTRY 0x80003154u
#define GTEE01_TEXT_START 0x80003100u
#define GTEE01_TEXT_END 0x8018B740u
#define GTEE01_OS_REPORT 0x80136174u

/* OSInit copies this stub to each exception vector and patches the li r3. */
#define GTEE01_VECTOR_STUB 0x80133F04u
#define GTEE01_VECTOR_STUB_END 0x80133F9Cu
#define GTEE01_VECTOR_STUB_NUMBER 0x80133F6Cu
#define GTEE01_DEFAULT_EXCEPTION_HANDLER 0x80133FA0u
/* Copied to the system call vector: toggles HID0 to flush the cache, then rfi. */
#define GTEE01_SYSTEM_CALL_STUB 0x80139F58u
#define GTEE01_SYSTEM_CALL_STUB_END 0x80139F74u

#endif
