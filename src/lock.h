/**
 * @file lock.h
 * @author Xin Li
 *
 * @brief Header for the PAM screen lock.
 */

#ifndef LOCK_H
#define LOCK_H

#ifndef DISABLE_LOCK

/** Show the screen lock. */
void ShowLockScreen(void);

/** Destroy the screen lock if it's up. */
void DestroyLockScreen(void);

#else
#   define ShowLockScreen()      (void)(0)
#   define DestroyLockScreen()   (0)
#endif

#endif /* LOCK_H */
