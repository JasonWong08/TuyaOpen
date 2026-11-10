/**
 * @file cute_eye.h
 * @brief Local CUTE eye and mouth renderer. Expression tokens stay on this board.
 */
#ifndef CUTE_EYE_H
#define CUTE_EYE_H

#include <stdbool.h>

void cute_eye_init(void);
void cute_eye_poll(void);

/**
 * Apply a view token when it is an eye expression.
 * Returns true when the command was drawn locally and must not go out the second UART.
 * Eye-color tokens (vc*) are applied locally and return false so the body can still ack them.
 */
bool cute_eye_take_command(const char *cmd);

#endif /* CUTE_EYE_H */
