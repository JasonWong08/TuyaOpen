/**
 * @file cute_eye_config.h
 * @brief Eye style defaults, same meaning as OpenCatEsp32S3.ino.
 *
 * CUTE_EYE_ROUND_DEFAULT is only the boot value. cute_eye_set_round()
 * switches round eyes and rounded trapezoids while the program is running.
 */
#ifndef CUTE_EYE_CONFIG_H
#define CUTE_EYE_CONFIG_H

/* 1: round cartoon eyes at boot. 0: rounded trapezoids at boot. */
#ifndef CUTE_EYE_ROUND_DEFAULT
#define CUTE_EYE_ROUND_DEFAULT 1
#endif

/* The right side of the glass sits over circuitry, so the face is placed
 * this many pixels to the right. Used by both CUTE and classic eyes.
 * The layout width is the panel width minus this shift. Columns to the left
 * stay black. */
#ifndef CUTE_EYE_VIEW_SHIFT_X
#define CUTE_EYE_VIEW_SHIFT_X 26
#endif

/* Vertical line through the shifted view, for checking alignment. */
#ifndef CUTE_EYE_VIEW_CENTER_LINE
#define CUTE_EYE_VIEW_CENTER_LINE 0
#endif

#endif /* CUTE_EYE_CONFIG_H */
