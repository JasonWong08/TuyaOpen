/**
 * @file ai_mode_free.h
 * @brief AI free mode module header
 *
 * This header file defines the functions for the AI free mode, which
 * enables free-form voice interaction without specific triggers.
 *
 * @copyright Copyright (c) 2021-2025 Tuya Inc. All Rights Reserved.
 *
 */

#ifndef __AI_MODE_FREE_H__
#define __AI_MODE_FREE_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/***********************************************************
************************macro define************************
***********************************************************/


/***********************************************************
***********************typedef define***********************
***********************************************************/


/***********************************************************
********************function declaration********************
***********************************************************/
/**
@brief Register free mode
@return OPERATE_RET Operation result
*/
OPERATE_RET ai_mode_free_register(void);

void ai_mode_free_request_exit(void);

/* True when this goodbye audio start is a repeat and must not be played. */
bool ai_mode_free_note_goodbye_tts_start(void);

/* True while a repeat goodbye stream should not be fed to the player. */
bool ai_mode_free_drop_duplicate_goodbye_tts(void);

/** Close listen/mic for a one-shot `>` sentence; PLAY_END returns to IDLE. */
OPERATE_RET ai_mode_free_prepare_text_inject(void);


#ifdef __cplusplus
}
#endif

#endif /* __AI_MODE_FREE_H__ */
