/**
 * @file cute_eye.h
 * @brief Local CUTE eye and mouth renderer. Expression tokens stay on this board.
 */
#ifndef CUTE_EYE_H
#define CUTE_EYE_H

#include <stdbool.h>

void cute_eye_init(void);
void cute_eye_poll(void);

/* Same switch as the vU / vu tokens. Round cartoon eyes when on. */
void cute_eye_set_round(bool on);
bool cute_eye_is_round(void);

/**
 * Apply a view token when it is an eye expression.
 * Returns true when the command was drawn locally and must not go out the second UART.
 * Eye-color tokens (vc*) are applied locally and return false so the body can still ack them.
 * While the body owns the face (no XAS yet, or XAs since), the expression
 * token is still applied here and also sent. vetL / velT already carry L / l,
 * so do not also send bare vL / vl. After XAS the token stays here.
 * This board does not draw a mouth.
 */
bool cute_eye_take_command(const char *cmd);

/* True after this board has sent XAS, until it sends XAs. Starts false. */
bool cute_eye_upper_owns_face(void);

/* Remember XAS / XAs from a line that was actually written to the body. */
void cute_eye_note_sent_line(const char *str);

/**
 * Incoming eye token from the second UART or the local serial port.
 * Returns true when the line was an eye command and has been applied.
 * Also accepts ASCII "Jr <hx> <ry>" gaze from the body (gamepad / App).
 */
bool cute_eye_accept_line(const char *cmd);

/**
 * Apply a body-forwarded Jr right-stick gaze. hx/ry are int8 stick units
 * (-125..125). Near-zero releases external gaze so idle saccades resume.
 */
void cute_eye_set_jr_gaze(int hx, int ry);

#endif /* CUTE_EYE_H */
