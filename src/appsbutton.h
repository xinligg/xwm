/**
 * @file appsbutton.h
 * @author Xin Li
 *
 * @brief Applications button tray component.
 *
 */

#ifndef APPS_BUTTON_H
#define APPS_BUTTON_H

struct TrayComponentType;

/*@{*/
#define InitializeAppsButtons()  (void)(0)
void StartupAppsButtons(void);
void ShutdownAppsButtons(void);
void DestroyAppsButtons(void);
/*@}*/

/** Create an applications button tray component.
 * @param iconName The name of the icon to use for the button.
 * @param label The label to use for the button.
 * @param popup Text to display in a popup window.
 * @param menuIndex The index of the root menu used as the app source.
 * @param width The width to use for the button (0 for default).
 * @param height The height to use for the button (0 for default).
 * @return A new tray button component.
 */
struct TrayComponentType *CreateAppsButton(const char *iconName,
                                           const char *label,
                                           const char *popup,
                                           int menuIndex,
                                           unsigned int width,
                                           unsigned int height);

/** Process an event that may be for the applications overlay.
 * @param event The event to process.
 * @return 1 if this event was handled, 0 otherwise.
 */
char ProcessAppsButtonEvent(const XEvent *event);

#endif /* APPS_BUTTON_H */
