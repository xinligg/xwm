/**
 * @file lock.c
 * @author Xin Li
 *
 * @brief PAM screen lock implementation.
 *
 * Brings up a borderless, fullscreen, override-redirect black window,
 * grabs the keyboard and pointer, and runs an internal event loop until
 * the user authenticates (or the X connection dies).
 *
 * The PAM service is hard-wired via the PAM_LOCK_SERVICE compile-time
 * macro (default: "login"), which typically routes pam_unix through the
 * setuid unix_chkpwd helper so the WM itself never needs to be setgid.
 */

#include "xwm.h"

#ifndef DISABLE_LOCK

#include <security/pam_appl.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "color.h"
#include "error.h"
#include "font.h"
#include "lock.h"
#include "main.h"
#include "misc.h"
#include "client.h"

/** PAM service to authenticate against. */
#ifndef PAM_LOCK_SERVICE
#   define PAM_LOCK_SERVICE  "login"
#endif

/** Maximum sizes for the password / message buffers. */
#define LOCK_PASSWORD_MAX   256
#define LOCK_MESSAGE_MAX    256

/** The lock screen itself (NULL means not locked). */
typedef struct {
   Window   window;
   Pixmap   pmap;
   Cursor   cursor;
   int      width, height;
   int      lineHeight;
   char     message[LOCK_MESSAGE_MAX];
   char     username[LOCK_MESSAGE_MAX];
   char     password[LOCK_PASSWORD_MAX];
   unsigned passwordLength;
} LockType;

static LockType *lock = NULL;

static void DrawLock(void);
static void ExposeLock(void);
static void BuildLines(char *userLine, char *passLine, char *msgLine);
static void UnlockLockScreen(void);
static void Authenticate(void);
static char HandleLockKeyPress(const XKeyEvent *event);

/*****************************************************************************
 * PAM plumbing
 *****************************************************************************/

/** PAM conversation callback.
 * Prompts are answered with the password captured so far; text/info
 * messages are stashed for the next redraw.
 */
static int LockConversation(int num_msg, const struct pam_message **msg,
                            struct pam_response **resp, void *appdata_ptr)
{
   struct pam_response *arr;
   const char *pw = (const char *)appdata_ptr;
   int x;
   int y;

   if(num_msg <= 0 || !resp || !msg) {
      return PAM_CONV_ERR;
   }

   arr = calloc((size_t)num_msg, sizeof(struct pam_response));
   if(!arr) {
      return PAM_BUF_ERR;
   }

   for(x = 0; x < num_msg; x++) {
      switch(msg[x]->msg_style) {
      case PAM_PROMPT_ECHO_ON:
      case PAM_PROMPT_ECHO_OFF:
         arr[x].resp_retcode = 0;
         arr[x].resp = strdup(pw ? pw : "");
         if(!arr[x].resp) {
            for(y = 0; y < x; y++) {
               free(arr[y].resp);
            }
            free(arr);
            return PAM_BUF_ERR;
         }
         break;
      case PAM_TEXT_INFO:
      case PAM_ERROR_MSG:
         arr[x].resp = NULL;
         arr[x].resp_retcode = 0;
         if(lock && msg[x]->msg) {
            strncpy(lock->message, msg[x]->msg, LOCK_MESSAGE_MAX - 1);
            lock->message[LOCK_MESSAGE_MAX - 1] = '\0';
         }
         break;
      default:
         for(y = 0; y < x; y++) {
            free(arr[y].resp);
         }
         free(arr);
         return PAM_CONV_ERR;
      }
   }

   *resp = arr;
   return PAM_SUCCESS;
}

/** Attempt to authenticate against PAM.
 * On success the lock is released; on failure the lock screen is redrawn
 * with the PAM error message and the bell rings.
 */
static void Authenticate(void)
{   pam_handle_t *pamh = NULL;
   struct pam_conv conv;
   const char *errmsg = NULL;
   char *tty;
   int status = PAM_AUTH_ERR;
   int acct = PAM_AUTH_ERR;
   int ok = 0;

   Assert(lock);

   lock->password[lock->passwordLength] = '\0';
   conv.conv = LockConversation;
   conv.appdata_ptr = lock->password;

    if(pam_start(PAM_LOCK_SERVICE, NULL, &conv, &pamh) == PAM_SUCCESS) {
       if(lock->username[0]) {
          pam_set_item(pamh, PAM_USER, lock->username);
       }
       tty = XDisplayName(NULL);
      if(tty) {
         pam_set_item(pamh, PAM_TTY, tty);
      }
      status = pam_authenticate(pamh, 0);
      if(status == PAM_SUCCESS) {
         acct = pam_acct_mgmt(pamh, 0);
         if(acct == PAM_SUCCESS) {
            ok = 1;
         } else {
            status = acct;
         }
      }
      errmsg = pam_strerror(pamh, status);
      pam_set_item(pamh, PAM_AUTHTOK, NULL);
      pam_end(pamh, ok ? 0 : (status | PAM_DATA_SILENT));
   } else {
      errmsg = "unable to initialize PAM";
   }

   /* Scrub the password from memory. */
   memset(lock->password, 0, sizeof(lock->password));
   lock->passwordLength = 0;

   if(ok) {
      UnlockLockScreen();
   } else {
      if(lock) {
         strncpy(lock->message, errmsg ? errmsg : "authentication failure",
                 LOCK_MESSAGE_MAX - 1);
         lock->message[LOCK_MESSAGE_MAX - 1] = '\0';
         DrawLock();
         JXBell(display, 100);
      }
   }
}

/*****************************************************************************
 * Screen lock
 *****************************************************************************/

/** Tear down any existing lock (a safety net from main's Restart). */
void DestroyLockScreen(void)
{
   if(lock) {
      UnlockLockScreen();
   }
}

/** Bring up the lock screen and run a nested event loop. */
void ShowLockScreen(void)
{
   const char *username;
   struct passwd *pw;
   XSetWindowAttributes attrs;
   Cursor cursor;
   XEvent event;
   ClientNode *np;
   int grab;
   int x;

   /* One lock at a time. */
   if(lock) {
      return;
   }

   lock = Allocate(sizeof(LockType));
   lock->username[0] = '\0';
   lock->message[0] = '\0';
   lock->password[0] = '\0';
   lock->passwordLength = 0;
   lock->width = rootWidth;
   lock->height = rootHeight;
   lock->lineHeight = GetStringHeight(FONT_MENU);

   username = getenv("USER");
   if(!username) {
      pw = getpwuid(geteuid());
      if(pw && pw->pw_name) {
         username = pw->pw_name;
      }
   }
   if(username) {
      strncpy(lock->username, username, LOCK_MESSAGE_MAX - 1);
      lock->username[LOCK_MESSAGE_MAX - 1] = '\0';
   }

   /* Release any grab a menu/dialog might still be holding, then
    * make sure the server has processed it before we re-grab. */
   JXUngrabKeyboard(display, CurrentTime);
   JXUngrabPointer(display, CurrentTime);
   JXSync(display, False);

   attrs.override_redirect = True;
   attrs.background_pixel = BlackPixel(display, rootScreen);
   attrs.colormap = rootColormap;
   attrs.event_mask = KeyPressMask | ExposureMask;
   lock->window = JXCreateWindow(display, rootWindow,
                                 0, 0, rootWidth, rootHeight, 0,
                                 rootDepth, InputOutput, rootVisual,
                                 CWOverrideRedirect | CWBackPixel
                                    | CWColormap | CWEventMask,
                                 &attrs);
   lock->pmap = JXCreatePixmap(display, rootWindow,
                               rootWidth, rootHeight, rootDepth);

   cursor = JXCreateFontCursor(display, XC_left_ptr);
   JXDefineCursor(display, lock->window, cursor);
   lock->cursor = cursor;

   DrawLock();
   JXMapRaised(display, lock->window);
   JXSync(display, False);
   JXSetInputFocus(display, lock->window, RevertToPointerRoot, CurrentTime);

   /* Blank the screen immediately, then bring back our own UI. */
   JXForceScreenSaver(display, ScreenSaverActive);
   DrawLock();

   /* Grab keyboard/pointer (retry up to 5 times). */
   for(grab = GrabNotViewable, x = 0; x < 5 && grab != GrabSuccess; x++) {
      grab = JXGrabKeyboard(display, lock->window, False,
                            GrabModeAsync, GrabModeAsync, CurrentTime);
      if(grab == GrabSuccess) {
         if(JXGrabPointer(display, lock->window, False,
                          ButtonPressMask | ButtonReleaseMask,
                          GrabModeAsync, GrabModeAsync,
                          None, None, CurrentTime) != GrabSuccess) {
            JXUngrabKeyboard(display, CurrentTime);
            grab = GrabNotViewable;
         }
      }
      if(grab != GrabSuccess) {
         JXSync(display, False);
      }
   }

   if(grab != GrabSuccess) {
      Warning(_("lock: unable to grab keyboard/pointer"));
      DestroyLockScreen();
      return;
   }

   /* Nested event loop: handle only what the lock needs. */
   while(lock) {
      JXNextEvent(display, &event);
      switch(event.type) {
      case Expose:
         if(event.xany.window == lock->window) {
            ExposeLock();
         }
         break;
      case KeyPress:
         if(event.xany.window == lock->window) {
            HandleLockKeyPress(&event.xkey);
         }
         break;
      case ButtonPress:
      case ButtonRelease:
         break;
      default:
         break;
      }
   }

   /* Give input focus back to the previously active client (if any). */
   np = GetActiveClient();
   if(np) {
      FocusClient(np);
   }

   /* Restart the screensaver timer. */
   JXForceScreenSaver(display, ScreenSaverReset);
}

/** Release the lock, unmap the fullscreen window, drop grabs. */
static void UnlockLockScreen(void)
{
   Assert(lock);

   if(lock->window) {
      JXUngrabKeyboard(display, CurrentTime);
      JXUngrabPointer(display, CurrentTime);
      JXSync(display, False);
      JXUnmapWindow(display, lock->window);
      JXDestroyWindow(display, lock->window);
      if(lock->cursor) {
         JXFreeCursor(display, lock->cursor);
      }
      if(lock->pmap) {
         JXFreePixmap(display, lock->pmap);
      }
   }

   Release(lock);
   lock = NULL;
}

/** Copy the pixmap onto the lock window. */
static void ExposeLock(void)
{
   if(!lock) {
      return;
   }
   JXCopyArea(display, lock->pmap, lock->window, rootGC,
              0, 0, rootWidth, rootHeight, 0, 0);
   JXFlush(display);
}

/** Render the lock screen into the pixmap. */
static void DrawLock(void)
{
   char userLine[LOCK_MESSAGE_MAX];
   char passLine[LOCK_MESSAGE_MAX];
   char msgLine[LOCK_MESSAGE_MAX];
   int panelWidth, panelHeight;
   int lineWidth, maxLineWidth;
   int lineWidthMsg;
   int x, y;

   BuildLines(userLine, passLine, msgLine);

   maxLineWidth = GetStringWidth(FONT_MENU, userLine);
   lineWidth = GetStringWidth(FONT_MENU, passLine);
   if(lineWidth > maxLineWidth) {
      maxLineWidth = lineWidth;
   }
   if(msgLine[0]) {
      lineWidthMsg = GetStringWidth(FONT_MENU, msgLine);
      if(lineWidthMsg > maxLineWidth) {
         maxLineWidth = lineWidthMsg;
      }
   }

   lock->lineHeight = GetStringHeight(FONT_MENU);

   panelWidth = maxLineWidth + 32;
   panelHeight = 3 * lock->lineHeight + 16;

   /* Full-screen black backdrop. */
   JXSetForeground(display, rootGC, BlackPixel(display, rootScreen));
   JXFillRectangle(display, lock->pmap, rootGC,
                   0, 0, rootWidth, rootHeight);

   /* Prompt panel centered on screen. */
   x = (rootWidth - panelWidth) / 2;
   y = (rootHeight - panelHeight) / 2;
   JXSetForeground(display, rootGC, colors[COLOR_MENU_BG]);
   JXFillRectangle(display, lock->pmap, rootGC, x, y, panelWidth, panelHeight);

   x += 16;
   JXSetForeground(display, rootGC, colors[COLOR_MENU_FG]);
   RenderString(lock->pmap, FONT_MENU, COLOR_MENU_FG,
                x, y + lock->lineHeight - 4, panelWidth, userLine);
   RenderString(lock->pmap, FONT_MENU, COLOR_MENU_FG, x, y
                + 2 * lock->lineHeight - 4, panelWidth, passLine);
   if(msgLine[0]) {
      RenderString(lock->pmap, FONT_MENU, COLOR_MENU_FG,
                   x, y + 3 * lock->lineHeight - 4, panelWidth, msgLine);
   }

   ExposeLock();
}

/** Build the three rendered lines from the current lock state. */
static void BuildLines(char *userLine, char *passLine, char *msgLine)
{
   int x;

   snprintf(userLine, LOCK_MESSAGE_MAX, "Login: %s", lock->username);

   {
      size_t pos;
      const char *label = "Password: ";
      for(pos = 0; label[pos] && pos < (LOCK_MESSAGE_MAX - 1); pos++) {
         passLine[pos] = label[pos];
      }
      for(x = 0; x < (int)lock->passwordLength
                && pos < (LOCK_MESSAGE_MAX - 1); x++) {
         passLine[pos++] = '*';
      }
      passLine[pos] = '\0';
   }

   if(lock->message[0]) {
      strncpy(msgLine, lock->message, LOCK_MESSAGE_MAX - 1);
      msgLine[LOCK_MESSAGE_MAX - 1] = '\0';
   } else {
      msgLine[0] = '\0';
   }
}

/** Process a key press; also triggers Authenticate on Enter. */
static char HandleLockKeyPress(const XKeyEvent *event)
{
   char keybuf[64];
   KeySym keysym;
   int len;
   int x;

   len = JXLookupString((XKeyEvent *)event, keybuf, sizeof(keybuf) - 1,
                        &keysym, NULL);
   keybuf[len] = '\0';

   switch(keysym) {
   case XK_BackSpace:
      if(lock->passwordLength > 0) {
         lock->passwordLength--;
      }
      break;
   case XK_Return:
   case XK_KP_Enter:
      Authenticate();
      break;
   default:
      for(x = 0; x < len; x++) {
         char ch = keybuf[x];
         if(ch >= 32 && ch < 127) {
            if(lock->passwordLength < LOCK_PASSWORD_MAX - 1) {
               lock->password[lock->passwordLength++] = ch;
            }
         }
      }
      break;
   }

   /* A successful Authenticate() tears the lock down. */
   if(!lock) {
      return 0;
   }

   DrawLock();
   return 1;
}

#endif /* DISABLE_LOCK */
