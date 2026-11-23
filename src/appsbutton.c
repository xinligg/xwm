/**
 * @file appsbutton.c
 * @author Xin Li
 *
 * @brief Applications button tray component.
 *
 * A tray button that opens a full-screen application grid (similar to
 * the GNOME 4 overview). Applications are collected from the selected
 * root menu and laid out in a paged grid. Selecting an icon launches the
 * application. Pages can be changed with the mouse wheel or the page
 * controls drawn at the bottom of the overlay.
 *
 */

#include "xwm.h"
#include "appsbutton.h"
#include "tray.h"
#include "icon.h"
#include "image.h"
#include "error.h"
#include "rootmenu.h"
#include "menu.h"
#include "main.h"
#include "client.h"
#include "font.h"
#include "color.h"
#include "button.h"
#include "misc.h"
#include "screen.h"
#include "popup.h"
#include "timing.h"
#include "command.h"
#include "cursor.h"
#include "settings.h"
#include "event.h"

#include <dirent.h>
#include <sys/stat.h>

#define APPS_ICON_SIZE    64
#define APPS_CELL_PAD     10
#define APPS_GRID_MARGIN  30

typedef struct AppEntry {
   IconNode *icon;
   char *name;
   char *command;
} AppEntry;

typedef struct AppsButtonType {

   TrayComponentType *cp;

   char *label;
   char *popup;
   char *iconName;
   IconNode *icon;
   int menuIndex;

   int mousex;
   int mousey;
   TimeType mouseTime;

   struct AppsButtonType *next;

} AppsButtonType;

typedef struct AppsOverlay {

   Window window;
   Pixmap pixmap;
   char active;

   const ScreenType *screen;
   int x, y;
   int width, height;

   AppEntry *apps;
   unsigned int appCount;

   int iconSize;
   int cellW, cellH;
   int padX, padY;
   int gridMargin;
   int cols, rows;
   int perPage;
   int page, pageCount;

   int gridX, gridY;
   int controlH, controlY;
   int prevX, prevW;
   int nextX, nextW;
   int buttonY, buttonH;

   int hover;

} AppsOverlay;

static AppsButtonType *buttons = NULL;
static AppsOverlay *overlay = NULL;

static void ABCreate(TrayComponentType *cp);
static void ABDestroy(TrayComponentType *cp);
static void ABSetSize(TrayComponentType *cp, int width, int height);
static void ABResize(TrayComponentType *cp);
static void ABDraw(TrayComponentType *cp);
static void ABProcessButtonPress(TrayComponentType *cp,
                                 int x, int y, int button);
static void ABProcessButtonRelease(TrayComponentType *cp,
                                   int x, int y, int button);
static void ABProcessMotionEvent(TrayComponentType *cp,
                                 int x, int y, int mask);
static void SignalAppsButton(const TimeType *now,
                             int x, int y, Window w, void *data);

static void ShowAppsOverlay(int menuIndex, const TrayComponentType *cp);
static void CloseAppsOverlay(void);
static void DrawAppsOverlay(void);
static void SetPage(int page);

/* ---------------------------------------------------------------------- */
/* Tray button component                                                  */
/* ---------------------------------------------------------------------- */

void StartupAppsButtons(void)
{
   AppsButtonType *bp;
   for(bp = buttons; bp; bp = bp->next) {
      if(bp->label) {
         bp->cp->requestedWidth = BUTTON_BORDER * 2;
         bp->cp->requestedWidth += GetStringWidth(FONT_TRAY, bp->label);
         bp->cp->requestedHeight = BUTTON_BORDER * 2;
         bp->cp->requestedHeight += GetStringHeight(FONT_TRAY);
      } else {
         bp->cp->requestedWidth = 0;
         bp->cp->requestedHeight = 0;
      }
      if(bp->iconName) {
         bp->icon = LoadNamedIcon(bp->iconName, 1, 1);
         if(JLIKELY(bp->icon)) {
            bp->cp->requestedWidth = Max(
              bp->cp->requestedWidth + BUTTON_BORDER,
              BUTTON_BORDER * 2);
            bp->cp->requestedWidth += bp->icon->width;
            bp->cp->requestedHeight = Max(
              bp->icon->height + BUTTON_BORDER * 2,
              bp->cp->requestedHeight);
         } else {
            Warning(_("could not load tray icon"));
         }
      }
   }
}

void DestroyAppsButtons(void)
{
   AppsButtonType *bp;
   ShutdownAppsButtons();
   while(buttons) {
      bp = buttons->next;
      UnregisterCallback(SignalAppsButton, buttons);
      if(buttons->label) {
         Release(buttons->label);
      }
      if(buttons->iconName) {
         Release(buttons->iconName);
      }
      if(buttons->popup) {
         Release(buttons->popup);
      }
      Release(buttons);
      buttons = bp;
   }
}

void ShutdownAppsButtons(void)
{
   if(overlay) {
      CloseAppsOverlay();
   }
}

TrayComponentType *CreateAppsButton(const char *iconName,
                                    const char *label,
                                    const char *popup,
                                    int menuIndex,
                                    unsigned int width,
                                    unsigned int height)
{

   AppsButtonType *bp;
   TrayComponentType *cp;

   if(JUNLIKELY((label == NULL || strlen(label) == 0)
      && (iconName == NULL || strlen(iconName) == 0))) {
      Warning(_("no icon or label for AppsButton"));
      return NULL;
   }

   bp = Allocate(sizeof(AppsButtonType));
   bp->next = buttons;
   buttons = bp;

   bp->icon = NULL;
   bp->iconName = CopyString(iconName);
   bp->label = CopyString(label);
   bp->popup = CopyString(popup);
   bp->menuIndex = menuIndex;

   cp = CreateTrayComponent();
   cp->object = bp;
   bp->cp = cp;
   cp->requestedWidth = width;
   cp->requestedHeight = height;

   bp->mousex = -settings.doubleClickDelta;
   bp->mousey = -settings.doubleClickDelta;

   cp->Create = ABCreate;
   cp->Destroy = ABDestroy;
   cp->SetSize = ABSetSize;
   cp->Resize = ABResize;
   cp->Redraw = ABDraw;

   cp->ProcessButtonPress = ABProcessButtonPress;
   cp->ProcessButtonRelease = ABProcessButtonRelease;
   if(popup || label) {
      cp->ProcessMotionEvent = ABProcessMotionEvent;
   }

   RegisterCallback(settings.popupDelay / 2, SignalAppsButton, bp);

   return cp;

}

void ABSetSize(TrayComponentType *cp, int width, int height)
{
   AppsButtonType *bp;
   int labelWidth, labelHeight;
   int iconWidth, iconHeight;
   int ratio;

   bp = (AppsButtonType*)cp->object;

   if(bp->label) {
      labelWidth = GetStringWidth(FONT_TRAY, bp->label);
      labelHeight = GetStringHeight(FONT_TRAY);
      if(bp->icon) {
         labelWidth += BUTTON_BORDER;
      }
   } else {
      labelWidth = 0;
      labelHeight = 0;
   }

   if(bp->icon && bp->icon->width && bp->icon->height) {
      iconWidth = bp->icon->width;
      iconHeight = bp->icon->height;
      ratio = (iconWidth << 16) / iconHeight;
      if(width > 0) {
         iconWidth = width - labelWidth - BUTTON_BORDER * 2;
         iconHeight = (iconWidth << 16) / ratio;
         height = Max(labelHeight, iconHeight) + BUTTON_BORDER * 2;
      } else if(height > 0) {
         iconHeight = height - BUTTON_BORDER * 2;
         iconWidth = (iconHeight * ratio) >> 16;
         width = iconWidth + labelWidth + BUTTON_BORDER * 2;
      } else {
         height = Max(labelHeight, iconHeight) + BUTTON_BORDER * 2;
         iconWidth = ((height - BUTTON_BORDER * 2) * ratio) >> 16;
         width = iconWidth + labelWidth + BUTTON_BORDER * 2;
      }
   } else {
      if(width > 0) {
         height = labelHeight + BUTTON_BORDER * 2;
      } else if(height > 0) {
         width = labelWidth + BUTTON_BORDER * 2;
      } else {
         height = labelHeight + BUTTON_BORDER * 2;
         width = labelWidth + BUTTON_BORDER * 2;
      }
   }

   cp->width = width;
   cp->height = height;

}

void ABCreate(TrayComponentType *cp)
{
   cp->pixmap = JXCreatePixmap(display, rootWindow,
                               cp->width, cp->height, rootDepth);
   ABDraw(cp);
}

void ABResize(TrayComponentType *cp)
{
   ABDestroy(cp);
   ABCreate(cp);
}

void ABDestroy(TrayComponentType *cp)
{
   if(cp->pixmap != None) {
      JXFreePixmap(display, cp->pixmap);
      cp->pixmap = None;
   }
}

void ABDraw(TrayComponentType *cp)
{
   ButtonNode button;
   AppsButtonType *bp;

   bp = (AppsButtonType*)cp->object;

   ClearTrayDrawable(cp);
   ResetButton(&button, cp->pixmap);
   if(cp->grabbed) {
      button.type = BUTTON_TRAY_ACTIVE;
   } else {
      button.type = BUTTON_TRAY;
   }
   button.width = cp->width;
   button.height = cp->height;
   button.border = settings.trayDecorations == DECO_MOTIF;
   button.x = 0;
   button.y = 0;
   button.font = FONT_TRAY;
   button.text = bp->label;
   button.icon = bp->icon;
   DrawButton(&button);

}

void ABProcessButtonPress(TrayComponentType *cp, int x, int y, int button)
{
   (void) cp;
   (void) x;
   (void) y;
   (void) button;
}

void ABProcessButtonRelease(TrayComponentType *cp, int x, int y, int button)
{
   AppsButtonType *bp = (AppsButtonType*)cp->object;
   (void) x;
   (void) y;
   if(button == Button1) {
      if(overlay && overlay->active) {
         CloseAppsOverlay();
      } else {
         ShowAppsOverlay(bp->menuIndex, cp);
      }
   } else if(button == Button3) {
      if(overlay && overlay->active) {
         CloseAppsOverlay();
      }
   }
}

void ABProcessMotionEvent(TrayComponentType *cp, int x, int y, int mask)
{
   AppsButtonType *bp = (AppsButtonType*)cp->object;
   (void) mask;
   bp->mousex = cp->screenx + x;
   bp->mousey = cp->screeny + y;
   GetCurrentTime(&bp->mouseTime);
}

void SignalAppsButton(const TimeType *now, int x, int y, Window w, void *data)
{
   AppsButtonType *bp = (AppsButtonType*)data;
   const char *popup;

   if(overlay && overlay->active) {
      return;
   }

   if(bp->popup) {
      popup = bp->popup;
   } else if(bp->label) {
      popup = bp->label;
   } else {
      return;
   }
   if(bp->cp->tray && bp->cp->tray->window == w &&
      abs(bp->mousex - x) < settings.doubleClickDelta &&
      abs(bp->mousey - y) < settings.doubleClickDelta) {
      if(GetTimeDifference(now, &bp->mouseTime) >= settings.popupDelay) {
         ShowPopup(x, y, popup, POPUP_BUTTON);
      }
   }
}

/* ---------------------------------------------------------------------- */
/* Application collection (XDG .desktop files)                            */
/* ---------------------------------------------------------------------- */

static char FileExists(const char *path)
{
   return access(path, F_OK) == 0;
}

/** Find an executable in PATH (or an absolute/relative path). */
static char FindInPath(const char *prog)
{
   char *path;
   char *dup;
   char *tok;
   char *save;
   char buf[PATH_MAX];

   if(!prog || !prog[0]) {
      return 0;
   }
   if(strchr(prog, '/')) {
      return access(prog, X_OK) == 0;
   }
   path = getenv("PATH");
   if(!path) {
      path = "/usr/local/bin:/usr/bin:/bin";
   }
   dup = CopyString(path);
   for(tok = strtok_r(dup, ":", &save); tok; tok = strtok_r(NULL, ":", &save)) {
      snprintf(buf, sizeof(buf), "%s/%s", tok, prog);
      if(access(buf, X_OK) == 0) {
         Release(dup);
         return 1;
      }
   }
   Release(dup);
   return 0;
}

/** Remove field codes (%f, %u, ...) from a desktop Exec value. */
static char *StripExecCodes(const char *exec)
{
   size_t len;
   char *out;
   size_t o;
   size_t i;
   char atToken;

   len = strlen(exec);
   out = Allocate(len + 1);
   o = 0;
   atToken = 1;
   for(i = 0; i < len; i++) {
      const char ch = exec[i];
      if(atToken && ch == '%' && i + 1 < len
         && strchr("fFuUdDnNickvm", exec[i + 1])) {
         i += 1;
         continue;
      }
      out[o++] = ch;
      atToken = (ch == ' ' || ch == '\t');
   }
   out[o] = '\0';

   /* Trim trailing whitespace. */
   while(o > 0 && (out[o - 1] == ' ' || out[o - 1] == '\t')) {
      out[--o] = '\0';
   }
   return out;
}

/** Resolve a .desktop Icon value to an icon. */
static IconNode *ResolveIcon(const char *icon)
{
   IconNode *result;
   char buf[PATH_MAX];
   static const char *const bases[] = {
      "/usr/share/icons", "/usr/local/share/icons"
   };
   static const char *const themes[] = { "hicolor" };
   static const char *const sizes[] = {
      "48x48", "64x64", "256x256", "128x128", "scalable", "96x96",
      "32x32", "22x22"
   };
   static const char *const exts[] = { "png", "svg", "xpm" };
   unsigned int b, t, s, e;

   if(!icon || !icon[0]) {
      return GetDefaultIcon();
   }

   /* Absolute path. */
   if(icon[0] == '/') {
      result = LoadNamedIcon(icon, 1, 1);
      if(result && result != &emptyIcon) {
         return result;
      }
      return GetDefaultIcon();
   }

   /* Configured icon paths / already-loaded icons. */
   result = LoadNamedIcon(icon, 1, 1);
   if(result) {
      return result;
   }

   /* Theme directories. */
   for(b = 0; b < sizeof(bases) / sizeof(bases[0]); b++) {
      for(t = 0; t < sizeof(themes) / sizeof(themes[0]); t++) {
         for(s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
            for(e = 0; e < sizeof(exts) / sizeof(exts[0]); e++) {
               snprintf(buf, sizeof(buf), "%s/%s/%s/apps/%s.%s",
                        bases[b], themes[t], sizes[s], icon, exts[e]);
               if(FileExists(buf)) {
                  result = LoadNamedIcon(buf, 1, 1);
                  if(result) {
                     return result;
                  }
               }
            }
         }
      }
   }

   /* Home theme directories. */
   {
      const char *home = getenv("HOME");
      if(home) {
         static const char *const homeBases[] = {
            "/.local/share/icons", "/.icons"
         };
         unsigned int h;
         for(h = 0; h < sizeof(homeBases) / sizeof(homeBases[0]); h++) {
            for(s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
               for(e = 0; e < sizeof(exts) / sizeof(exts[0]); e++) {
                  snprintf(buf, sizeof(buf), "%s%s/hicolor/%s/apps/%s.%s",
                           home, homeBases[h], sizes[s], icon, exts[e]);
                  if(FileExists(buf)) {
                     result = LoadNamedIcon(buf, 1, 1);
                     if(result) {
                        return result;
                     }
                  }
               }
            }
         }
      }
   }

   /* Pixmaps. */
   {
      static const char *const pixmapDirs[] = { "/usr/share/pixmaps" };
      static const char *const pexts[] = { "png", "xpm", "svg" };
      unsigned int p, pe;
      for(p = 0; p < sizeof(pixmapDirs) / sizeof(pixmapDirs[0]); p++) {
         for(pe = 0; pe < sizeof(pexts) / sizeof(pexts[0]); pe++) {
            snprintf(buf, sizeof(buf), "%s/%s.%s",
                     pixmapDirs[p], icon, pexts[pe]);
            if(FileExists(buf)) {
               result = LoadNamedIcon(buf, 1, 1);
               if(result) {
                  return result;
               }
            }
         }
      }
   }

   return GetDefaultIcon();
}

/** Append an application entry (skipping duplicate commands). */
static void AddAppName(AppEntry **apps, unsigned int *count,
                       unsigned int *capacity,
                       const char *name, const char *command,
                       const char *icon)
{
   AppEntry *entry;
   unsigned int x;

   for(x = 0; x < *count; x++) {
      if((*apps)[x].command && !strcmp((*apps)[x].command, command)) {
         return;
      }
   }

   if(*count >= *capacity) {
      *capacity = *capacity ? *capacity * 2 : 64;
      *apps = realloc(*apps, *capacity * sizeof(AppEntry));
   }
   entry = &((*apps)[*count]);
   entry->name = CopyString(name);
   entry->command = CopyString(command);
   entry->icon = ResolveIcon(icon);
   *count += 1;
}

/** Parse a single .desktop file. */
static void ParseDesktopFile(const char *path, AppEntry **apps,
                             unsigned int *count, unsigned int *capacity)
{
   FILE *fp;
   char line[8192];
   char name[512];
   char exec[4096];
   char icon[1024];
   char tryexec[512];
   char type[64];
   char noDisplay;
   char hidden;
   char inMainGroup;
   char *stripped;

   fp = fopen(path, "r");
   if(!fp) {
      return;
   }

   name[0] = '\0';
   exec[0] = '\0';
   icon[0] = '\0';
   tryexec[0] = '\0';
   type[0] = '\0';
   noDisplay = 0;
   hidden = 0;
   inMainGroup = 0;

   while(fgets(line, sizeof(line), fp)) {
      char *nl = strpbrk(line, "\r\n");
      if(nl) {
         *nl = '\0';
      }
      if(line[0] == '[') {
         if(inMainGroup) {
            break;
         }
         inMainGroup = (strncmp(line, "[Desktop Entry]", 15) == 0);
         continue;
      }
      if(!inMainGroup || line[0] == '#' || line[0] == '\0') {
         continue;
      }

      {
         char *eq = strchr(line, '=');
         char *key;
         char *value;
         char *semi;
         if(!eq) {
            continue;
         }
         *eq = '\0';
         key = line;
         value = eq + 1;
         if(*value == '\0') {
            continue;
         }

         switch(*value) {
         case 't': case 'T':
            if(!strcmp(key, "NoDisplay") || !strcmp(key, "Hidden")) {
               if(!strncmp(value, "true", 4)) {
                  if(*key == 'H') {
                     hidden = 1;
                  } else {
                     noDisplay = 1;
                  }
               }
            }
            break;
         default:
            break;
         }

         if(!strcmp(key, "Type")) {
            snprintf(type, sizeof(type), "%s", value);
         } else if(!strcmp(key, "Name")) {
            snprintf(name, sizeof(name), "%s", value);
         } else if(!strcmp(key, "Exec")) {
            snprintf(exec, sizeof(exec), "%s", value);
         } else if(!strcmp(key, "Icon")) {
            /* Strip any trailing size spec (Icon=Wine;64). */
            snprintf(icon, sizeof(icon), "%s", value);
            semi = strchr(icon, ';');
            if(semi) {
               *semi = '\0';
            }
         } else if(!strcmp(key, "TryExec")) {
            snprintf(tryexec, sizeof(tryexec), "%s", value);
         }
      }
   }
   fclose(fp);

   if(name[0] == '\0' || exec[0] == '\0' || noDisplay || hidden) {
      return;
   }
   if(type[0] != '\0' && strcmp(type, "Application") != 0) {
      return;
   }
   if(tryexec[0] != '\0' && !FindInPath(tryexec)) {
      return;
   }

   stripped = StripExecCodes(exec);
   if(stripped[0] != '\0') {
      AddAppName(apps, count, capacity, name, stripped, icon);
   }
   Release(stripped);
}

static void ScanDir(const char *dir, AppEntry **apps,
                    unsigned int *count, unsigned int *capacity, int depth);

/** Scan a directory for .desktop files (recursively). */
static void ScanDir(const char *dir, AppEntry **apps,
                    unsigned int *count, unsigned int *capacity, int depth)
{
   DIR *d;
   struct dirent *ent;
   struct stat st;
   char path[PATH_MAX];

   if(depth > 3) {
      return;
   }
   d = opendir(dir);
   if(!d) {
      return;
   }
   while((ent = readdir(d)) != NULL) {
      const size_t nameLen = strlen(ent->d_name);
      if(ent->d_name[0] == '.') {
         continue;
      }
      snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name);
      if(stat(path, &st) != 0) {
         continue;
      }
      if(S_ISDIR(st.st_mode)) {
         ScanDir(path, apps, count, capacity, depth + 1);
      } else if(nameLen > 8
                && !strcmp(ent->d_name + nameLen - 8, ".desktop")) {
         ParseDesktopFile(path, apps, count, capacity);
      }
   }
   closedir(d);
}

/** Add applications found in one data directory. */
static void ScanDataDir(const char *dataDir, AppEntry **apps,
                        unsigned int *count, unsigned int *capacity)
{
   char path[PATH_MAX];
   if(!dataDir || !dataDir[0]) {
      return;
   }
   snprintf(path, sizeof(path), "%s/applications", dataDir);
   ScanDir(path, apps, count, capacity, 0);
}

/** Build the application list from .desktop files. */
static void BuildApps(AppEntry **apps, unsigned int *count)
{
   unsigned int capacity;
   char *dirs;
   char *dup;
   char *tok;
   char *save;
   const char *home;

   *apps = NULL;
   *count = 0;
   capacity = 0;

   /* XDG_DATA_HOME (default ~/.local/share). */
   {
      const char *xdhd = getenv("XDG_DATA_HOME");
      if(xdhd && xdhd[0]) {
         ScanDataDir(xdhd, apps, count, &capacity);
      } else {
         home = getenv("HOME");
         if(home) {
            char path[PATH_MAX];
            snprintf(path, sizeof(path), "%s/.local/share", home);
            ScanDataDir(path, apps, count, &capacity);
         }
      }
   }

   /* XDG_DATA_DIRS (default /usr/local/share:/usr/share). */
   dirs = getenv("XDG_DATA_DIRS");
   if(dirs && dirs[0]) {
      dup = CopyString(dirs);
      for(tok = strtok_r(dup, ":", &save); tok;
          tok = strtok_r(NULL, ":", &save)) {
         ScanDataDir(tok, apps, count, &capacity);
      }
      Release(dup);
   } else {
      ScanDataDir("/usr/local/share", apps, count, &capacity);
      ScanDataDir("/usr/share", apps, count, &capacity);
   }

   (void) capacity;
}

/* ---------------------------------------------------------------------- */
/* Overlay layout and rendering                                           */
/* ---------------------------------------------------------------------- */

static void ComputeLayout(void)
{
   int labelHeight;
   int gridHeight;
   int ref;
   double scale;

   labelHeight = GetStringHeight(FONT_MENU);

   /* Scale icon size, spacing and margins with the screen size. */
   ref = overlay->width < overlay->height ? overlay->width : overlay->height;
   scale = (double) ref / 768.0;
   if(scale < 0.6) {
      scale = 0.6;
   } else if(scale > 2.5) {
      scale = 2.5;
   }

   overlay->iconSize = (int) (APPS_ICON_SIZE * scale + 0.5);
   if(overlay->iconSize < 32) {
      overlay->iconSize = 32;
   }
   overlay->padX = (int) (APPS_CELL_PAD * scale + 0.5);
   overlay->padY = (int) (APPS_CELL_PAD * scale + 0.5);
   overlay->gridMargin = (int) (APPS_GRID_MARGIN * scale + 0.5);

   overlay->cellW = overlay->iconSize + overlay->padX * 2;
   overlay->cellH = overlay->iconSize + labelHeight + overlay->padY * 3;

   overlay->controlH = labelHeight + (int) (24 * scale + 0.5);

   gridHeight = overlay->height - overlay->controlH - overlay->gridMargin;
   if(gridHeight < overlay->cellH) {
      gridHeight = overlay->cellH;
   }

   overlay->cols = overlay->width / overlay->cellW;
   if(overlay->cols < 1) {
      overlay->cols = 1;
   }
   overlay->rows = gridHeight / overlay->cellH;
   if(overlay->rows < 1) {
      overlay->rows = 1;
   }

   overlay->perPage = overlay->cols * overlay->rows;

   if(overlay->appCount == 0) {
      overlay->pageCount = 1;
   } else {
      overlay->pageCount =
        (overlay->appCount + overlay->perPage - 1) / overlay->perPage;
   }
   if(overlay->page >= overlay->pageCount) {
      overlay->page = overlay->pageCount - 1;
   }
   if(overlay->page < 0) {
      overlay->page = 0;
   }

   overlay->gridX = (overlay->width - overlay->cols * overlay->cellW) / 2;
   if(overlay->gridX < 0) {
      overlay->gridX = 0;
   }
   overlay->gridY = overlay->gridMargin / 2
                  + (gridHeight - overlay->rows * overlay->cellH) / 2;
   if(overlay->gridY < 0) {
      overlay->gridY = 0;
   }

   overlay->controlY = overlay->height - overlay->controlH;
   overlay->buttonH = overlay->controlH - 8;
   overlay->buttonY = overlay->controlY + 4;
   overlay->prevW = overlay->buttonH;
   overlay->nextW = overlay->buttonH;
   overlay->prevX = overlay->width / 2 - 80;
   overlay->nextX = overlay->width / 2 + 80 - overlay->nextW;
}

/** Map window-local coordinates to an app index (-1 if none). */
static int GetHoverIndex(int px, int py)
{
   int col, row, pos, index;

   if(px < overlay->gridX || py < overlay->gridY) {
      return -1;
   }
   col = (px - overlay->gridX) / overlay->cellW;
   if(col >= overlay->cols) {
      return -1;
   }
   row = (py - overlay->gridY) / overlay->cellH;
   if(row >= overlay->rows) {
      return -1;
   }

   pos = row * overlay->cols + col;
   if(pos >= overlay->perPage) {
      return -1;
   }
   index = overlay->page * overlay->perPage + pos;
   if((unsigned int) index >= overlay->appCount) {
      return -1;
   }
   return index;
}

static char InButton(int px, int py, int x, int w)
{
   return px >= x && px < x + w
       && py >= overlay->buttonY && py < overlay->buttonY + overlay->buttonH;
}

/** Render the overlay to its pixmap and copy it to the window. */
static void DrawAppsOverlay(void)
{
   ButtonNode button;
   unsigned int i;
   int start, end;
   int pos, row, col, cx, cy;
   int strW, tx, ty;
   char buf[32];

   /* Background. */
   JXSetForeground(display, rootGC, colors[COLOR_MENU_BG]);
   JXFillRectangle(display, overlay->pixmap, rootGC,
                   0, 0, overlay->width, overlay->height);

   start = overlay->page * overlay->perPage;
   end = start + overlay->perPage;
   if((unsigned int) end > overlay->appCount) {
      end = overlay->appCount;
   }

   for(i = start; i < (unsigned int) end; i++) {
      pos = (int) i - start;
      row = pos / overlay->cols;
      col = pos % overlay->cols;
      cx = overlay->gridX + col * overlay->cellW;
      cy = overlay->gridY + row * overlay->cellH;

       if((int) i == overlay->hover) {
          JXSetForeground(display, rootGC, colors[COLOR_MENU_ACTIVE_BG1]);
          JXFillRectangle(display, overlay->pixmap, rootGC,
                          cx + overlay->padX, cy + overlay->padY,
                          overlay->cellW - overlay->padX * 2,
                          overlay->cellH - overlay->padY * 2);
       }

       if(overlay->apps[i].icon) {
          PutIcon(overlay->apps[i].icon, overlay->pixmap,
                  colors[COLOR_MENU_FG],
                  cx + (overlay->cellW - overlay->iconSize) / 2,
                  cy + overlay->padY,
                  overlay->iconSize, overlay->iconSize);
       }

       ty = cy + overlay->padY + overlay->iconSize + overlay->padY;
      if(overlay->apps[i].name) {
         strW = GetStringWidth(FONT_MENU, overlay->apps[i].name);
         tx = cx + (overlay->cellW - strW) / 2;
         if(tx < cx) {
            tx = cx;
         }
         RenderString(overlay->pixmap, FONT_MENU,
                      (i == (unsigned int) overlay->hover)
                      ? COLOR_MENU_ACTIVE_FG : COLOR_MENU_FG,
                      tx, ty, overlay->cellW, overlay->apps[i].name);
      }
   }

   /* Page controls. */
   if(overlay->pageCount > 1) {

      ResetButton(&button, overlay->pixmap);
      button.border = 1;
      button.font = FONT_MENU;
      button.alignment = ALIGN_CENTER;
      button.type = BUTTON_MENU;
      button.text = NULL;
      button.icon = NULL;

      button.width = overlay->prevW;
      button.height = overlay->buttonH;
      button.x = overlay->prevX;
      button.y = overlay->buttonY;
      button.text = (overlay->page > 0) ? "<" : "";
      DrawButton(&button);

      button.width = overlay->nextW;
      button.height = overlay->buttonH;
      button.x = overlay->nextX;
      button.y = overlay->buttonY;
      button.text = (overlay->page < overlay->pageCount - 1) ? ">" : "";
      DrawButton(&button);

      snprintf(buf, sizeof(buf), "%d / %d",
               overlay->page + 1, overlay->pageCount);
      strW = GetStringWidth(FONT_MENU, buf);
      RenderString(overlay->pixmap, FONT_MENU, COLOR_MENU_FG,
                   overlay->width / 2 - strW / 2,
                   overlay->controlY + (overlay->controlH
                     - GetStringHeight(FONT_MENU)) / 2,
                   overlay->width, buf);

   } else if(overlay->appCount == 0) {
      snprintf(buf, sizeof(buf), "%s", _("No applications"));
      strW = GetStringWidth(FONT_MENU, buf);
      RenderString(overlay->pixmap, FONT_MENU, COLOR_MENU_FG,
                   overlay->width / 2 - strW / 2, overlay->height / 2,
                   overlay->width, buf);
   }

   JXCopyArea(display, overlay->pixmap, overlay->window, rootGC,
              0, 0, overlay->width, overlay->height, 0, 0);
   JXFlush(display);
}

/** Set the current page and redraw. */
static void SetPage(int page)
{
   if(page < 0) {
      page = 0;
   }
   if(page >= overlay->pageCount) {
      page = overlay->pageCount - 1;
   }
   if(page == overlay->page) {
      return;
   }
   overlay->page = page;
   overlay->hover = -1;
   DrawAppsOverlay();
}

/* ---------------------------------------------------------------------- */
/* Overlay lifecycle                                                      */
/* ---------------------------------------------------------------------- */

/** Show the application grid overlay. */
static void ShowAppsOverlay(int menuIndex, const TrayComponentType *cp)
{
   XSetWindowAttributes attr;
   AppEntry *apps;
   unsigned int count;
   const ScreenType *sp;

   if(!GrabMouse(rootWindow)) {
      return;
   }
   if(JXGrabKeyboard(display, rootWindow, False, GrabModeAsync,
                     GrabModeAsync, CurrentTime) != GrabSuccess) {
      JXUngrabPointer(display, CurrentTime);
      return;
   }

   overlay = Allocate(sizeof(AppsOverlay));
   memset(overlay, 0, sizeof(AppsOverlay));

   apps = NULL;
   count = 0;
   if(cp) {
      sp = GetCurrentScreen(cp->screenx, cp->screeny);
   } else {
      sp = GetMouseScreen();
   }
   overlay->screen = sp;
   overlay->x = sp->x;
   overlay->y = sp->y;
   overlay->width = sp->width;
   overlay->height = sp->height;
   overlay->page = 0;
   overlay->hover = -1;

   (void) menuIndex;

   BuildApps(&apps, &count);
   overlay->apps = apps;
   overlay->appCount = count;

   ComputeLayout();

   attr.override_redirect = True;
   attr.background_pixel = colors[COLOR_MENU_BG];
   attr.event_mask = ExposureMask
                   | ButtonPressMask
                   | ButtonReleaseMask
                   | PointerMotionMask
                   | KeyPressMask;
   overlay->window = JXCreateWindow(display, rootWindow,
                                    overlay->x, overlay->y,
                                    overlay->width, overlay->height, 0,
                                    rootDepth, InputOutput, rootVisual,
                                    CWOverrideRedirect | CWBackPixel
                                    | CWEventMask, &attr);
   overlay->pixmap = JXCreatePixmap(display, rootWindow,
                                    overlay->width, overlay->height,
                                    rootDepth);

   JXMapRaised(display, overlay->window);
   JXSync(display, False);

   overlay->active = 1;
   DrawAppsOverlay();
}

/** Close the application grid overlay. */
static void CloseAppsOverlay(void)
{
   unsigned int x;

   if(!overlay) {
      return;
   }

   JXUngrabKeyboard(display, CurrentTime);
   JXUngrabPointer(display, CurrentTime);

   if(overlay->window != None) {
      JXDestroyWindow(display, overlay->window);
   }
   if(overlay->pixmap != None) {
      JXFreePixmap(display, overlay->pixmap);
   }

   for(x = 0; x < overlay->appCount; x++) {
      if(overlay->apps[x].name) {
         Release(overlay->apps[x].name);
      }
      if(overlay->apps[x].command) {
         Release(overlay->apps[x].command);
      }
   }
   if(overlay->apps) {
      free(overlay->apps);
   }

   Release(overlay);
   overlay = NULL;

   RefocusClient();
   JXFlush(display);
}

/** Launch the application at the given index. */
static void LaunchApp(int index)
{
   char *command;
   char *cmdCopy;
   if(index < 0 || (unsigned int) index >= overlay->appCount) {
      return;
   }
   command = overlay->apps[index].command;
   if(!command) {
      return;
   }
   /* CloseAppsOverlay() frees the command string, so copy it first. */
   cmdCopy = CopyString(command);
   CloseAppsOverlay();
   RunCommand(cmdCopy);
   Release(cmdCopy);
}

/** Handle a key press while the overlay is active. */
static void HandleOverlayKeyPress(const XKeyEvent *event)
{
   KeySym ks;
   int start, end;

   XLookupString((XKeyEvent*) event, NULL, 0, &ks, NULL);
   start = overlay->page * overlay->perPage;

   switch(ks) {
   case XK_Escape:
      CloseAppsOverlay();
      break;
   case XK_Return:
   case XK_KP_Enter:
      if(overlay->hover >= 0) {
         LaunchApp(overlay->hover);
      }
      break;
   case XK_Left:
      if(overlay->hover > start) {
         overlay->hover -= 1;
         DrawAppsOverlay();
      }
      break;
   case XK_Right:
      end = start + overlay->perPage;
      if((unsigned int) end > overlay->appCount) {
         end = overlay->appCount;
      }
      if(overlay->hover >= 0 && overlay->hover + 1 < end) {
         overlay->hover += 1;
         DrawAppsOverlay();
      } else if(overlay->hover < 0 && end > start) {
         overlay->hover = start;
         DrawAppsOverlay();
      }
      break;
   case XK_Up:
      if(overlay->hover - overlay->cols >= start) {
         overlay->hover -= overlay->cols;
         DrawAppsOverlay();
      }
      break;
   case XK_Down:
      if(overlay->hover + overlay->cols < (int) overlay->appCount) {
         overlay->hover += overlay->cols;
         DrawAppsOverlay();
      } else if(overlay->hover < 0 && (int) overlay->appCount > start) {
         overlay->hover = start;
         DrawAppsOverlay();
      }
      break;
   case XK_Prior:
      SetPage(overlay->page - 1);
      break;
   case XK_Next:
      SetPage(overlay->page + 1);
      break;
   case XK_Home:
      SetPage(0);
      break;
   case XK_End:
      SetPage(overlay->pageCount - 1);
      break;
   default:
      break;
   }
}

/** Process an event that may target the overlay window. */
char ProcessAppsButtonEvent(const XEvent *event)
{
   int x, y;
   int hover;
   int index;

   if(!overlay || !overlay->active) {
      return 0;
   }

   switch(event->type) {
   case Expose:
      if(event->xexpose.window == overlay->window
         && event->xexpose.count == 0) {
         DrawAppsOverlay();
      }
      return 1;

   case MotionNotify:
      x = event->xmotion.x;
      y = event->xmotion.y;
      hover = GetHoverIndex(x, y);
      if(hover != overlay->hover) {
         overlay->hover = hover;
         DrawAppsOverlay();
      }
      return 1;

   case ButtonPress:
      if(event->xbutton.button == Button4) {
         SetPage(overlay->page - 1);
      } else if(event->xbutton.button == Button5) {
         SetPage(overlay->page + 1);
      }
      return 1;

   case ButtonRelease:
      x = event->xbutton.x;
      y = event->xbutton.y;
      if(event->xbutton.button == Button3) {
         CloseAppsOverlay();
         return 1;
      }
      if(InButton(x, y, overlay->prevX, overlay->prevW)) {
         SetPage(overlay->page - 1);
         return 1;
      }
      if(InButton(x, y, overlay->nextX, overlay->nextW)) {
         SetPage(overlay->page + 1);
         return 1;
      }
      index = GetHoverIndex(x, y);
      if(index >= 0) {
         LaunchApp(index);
      } else {
         CloseAppsOverlay();
      }
      return 1;

   case KeyPress:
      HandleOverlayKeyPress(&event->xkey);
      return 1;

   default:
      return 1;
   }
}
