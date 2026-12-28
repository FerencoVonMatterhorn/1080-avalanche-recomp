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
/* The token at the start of each frame. Nothing waits for it, only for 0xB000 in frame_end. */
#define GTEE01_FRAME_BEGIN_TOKEN 0xB001u
/* GXGetFifoPtrs. The game only keeps the highest fill level of the FIFO from it. */
#define GTEE01_GET_FIFO_PTRS 0x801542C8u
#define GTEE01_GET_FIFO_PTRS_SIZE 0x98u
/* 448/480. Only the race cameras' aspect ratio is made from it. */
#define GTEE01_ASPECT_FACTOR 0x802E2928u
/* The 2D display, for wide.c. */
#define GTEE01_RACE_DRAW 0x8006E96Cu
#define GTEE01_FRAME_END 0x80097D94u
#define GTEE01_TRANSITION_DRAW 0x800E8138u /* the fade from one state to another */
#define GTEE01_TRANSITION_DRAW_SIZE 0x720u
#define GTEE01_SET_PROJECTION 0x80159E08u /* GXSetProjection(matrix, type) */
#define GTEE01_SCREEN_PROJECTION 0x802266D0u /* 640x448, shared by all 2D scenes and text */
#define GTEE01_GX_DATA 0x802E4388u /* points to the SDK's copy of the GX registers */
#define GTEE01_GX_PROJECTION 1240u /* in there: type, then six floats */
#define GTEE01_SCENE_BEGIN 0x8001ECDCu /* both load the shared projection */
#define GTEE01_TEXT_BEGIN 0x80040D3Cu
/* A 2D scene is a tree: roots and groups of 48 bytes with a name, and objects. */
#define GTEE01_DRAW_ROOT 0x8001F9D4u   /* (scene, number of the root) */
#define GTEE01_DRAW_GROUP 0x8001F8E8u  /* (scene, group) */
#define GTEE01_DRAW_INNER_GROUP 0x8001F968u /* where it draws objects of a group inside, r28 */
#define GTEE01_DRAW_OBJECT 0x8001EF3Cu /* (scene data, object, flag) */
#define GTEE01_RACE_DISPLAY 0x80283FF8u /* the scene with time, speed, map and so on */
#define GTEE01_DRAW_BALANCE 0x800BA4B8u /* draws the balance meter's objects itself */
#define GTEE01_DRAW_BALANCE_SIZE 0xCC0u
#define GTEE01_DRAW_PART 0x800BBA98u /* called for the display's moving parts */
#define GTEE01_DRAW_PART_SIZE 0x1A20u
#define GTEE01_DRAWN_PLAYER 0x802E1034u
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
