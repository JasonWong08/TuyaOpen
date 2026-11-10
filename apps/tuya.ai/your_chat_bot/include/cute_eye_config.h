/**
 * @file cute_eye_config.h
 * @brief Eye style switch, same meaning as OpenCatEsp32S3.ino.
 *
 * Leave CUTE commented for the original rounded trapezoid eyes.
 * Define CUTE for the round cartoon eyes.
 */
#ifndef CUTE_EYE_CONFIG_H
#define CUTE_EYE_CONFIG_H

/* Round cartoon eyes. Comment this out for rounded trapezoids. */
#define CUTE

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
