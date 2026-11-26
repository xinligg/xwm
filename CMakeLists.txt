############################################################################
# XWM CMake build (replaces the former autoconf/automake setup).
############################################################################

cmake_minimum_required(VERSION 3.16)
project(xwm VERSION 1.1.0 LANGUAGES C)

include(CheckCSourceCompiles)
include(CheckFunctionExists)
include(CheckIncludeFile)
include(CheckSymbolExists)
include(GNUInstallDirs)

# GNUInstallDirs keeps CMAKE_INSTALL_SYSCONFDIR relative ("etc"). With prefix=/usr
# that installs config into /usr/etc, while CMAKE_INSTALL_FULL_SYSCONFDIR (used by
# SYSTEM_CONFIG below) already resolves to /etc. Normalize the install destination
# to match unless the packager supplied an explicit value (e.g. Debian passes /etc).
if(CMAKE_INSTALL_PREFIX STREQUAL "/usr" AND CMAKE_INSTALL_SYSCONFDIR STREQUAL "etc")
  set(CMAKE_INSTALL_SYSCONFDIR "/etc")
endif()

find_package(PkgConfig QUIET)

############################################################################
# Options (the former ./configure --enable/--disable switches).
############################################################################
option(ENABLE_CONFIRM  "build with confirm dialogs"           ON)
option(ENABLE_ICONS    "build with icon support"              ON)
option(ENABLE_PNG      "build with PNG image support"         ON)
option(ENABLE_JPEG     "build with JPEG image support"        ON)
option(ENABLE_XBM      "build with XBM image support"         ON)
option(ENABLE_XPM      "build with XPM image support"         ON)
option(ENABLE_XFT      "build with Xft font support"          ON)
option(ENABLE_PANGO    "build with Pango font support"        ON)
option(ENABLE_XRENDER  "build with the XRender extension"     ON)
option(ENABLE_SHAPE    "build with the shape extension"       ON)
option(ENABLE_XMU      "build with Xmu support"               ON)
option(ENABLE_XINERAMA "build with Xinerama support"          ON)
option(ENABLE_PAM      "build with PAM screen lock support"   ON)
option(ENABLE_CAIRO    "build with Cairo support (needs rsvg)" ON)
option(ENABLE_RSVG     "build with rsvg support (needs Cairo)" ON)
option(ENABLE_NLS      "build with native language support"   ON)
option(ENABLE_DEBUG    "build XWM for debugging"              OFF)

############################################################################
# Helper macros.
############################################################################

# Find a dependency via pkg-config, falling back to header/library lookups.
# Populates ${NAME}_FOUND, ${NAME}_INCLUDE_DIRS, ${NAME}_LIBRARY_DIRS and
# ${NAME}_LIBRARIES.
macro(xwm_find NAME pkg header library)
   set(${NAME}_FOUND FALSE)
   set(${NAME}_INCLUDE_DIRS "")
   set(${NAME}_LIBRARY_DIRS "")
   set(${NAME}_LIBRARIES "")
   if(PKG_CONFIG_FOUND)
      pkg_check_modules(PC_${NAME} QUIET ${pkg})
      if(PC_${NAME}_FOUND)
         set(${NAME}_FOUND TRUE)
         set(${NAME}_INCLUDE_DIRS ${PC_${NAME}_INCLUDE_DIRS})
         set(${NAME}_LIBRARY_DIRS ${PC_${NAME}_LIBRARY_DIRS})
         if(PC_${NAME}_LINK_LIBRARIES)
            set(${NAME}_LIBRARIES ${PC_${NAME}_LINK_LIBRARIES})
         else()
            set(${NAME}_LIBRARIES ${PC_${NAME}_LIBRARIES})
         endif()
      endif()
   endif()
   if(NOT ${NAME}_FOUND)
      find_path(${NAME}_INCLUDE_DIR ${header})
      find_library(${NAME}_LIBRARY ${library})
      if(${NAME}_INCLUDE_DIR AND ${NAME}_LIBRARY)
         set(${NAME}_FOUND TRUE)
         set(${NAME}_INCLUDE_DIRS ${${NAME}_INCLUDE_DIR})
         set(${NAME}_LIBRARIES ${${NAME}_LIBRARY})
      endif()
   endif()
endmacro()

# Compile/link probe of a feature: includes ${X11_INCLUDES} plus the given
# include dirs, and links the accumulated libraries plus the given ones
# (the AC_CHECK_LIB equivalent for one symbol).  ${headers} may name
# several headers; all must be present for the probe to succeed.
macro(xwm_probe headers symbol found extra_includes extra_libraries)
   set(CMAKE_REQUIRED_INCLUDES ${X11_INCLUDES} ${extra_includes})
   set(CMAKE_REQUIRED_LIBRARIES ${XWM_LIBRARIES} ${extra_libraries})
   set(CMAKE_REQUIRED_FLAGS "")
   set(CMAKE_REQUIRED_QUIET TRUE)
   set(xwm_probe_source "")
   foreach(xwm_probe_header ${headers})
      string(APPEND xwm_probe_source "#include <${xwm_probe_header}>\n")
   endforeach()
   string(APPEND xwm_probe_source
      "int main(void) { return (void *) &${symbol} ? 0 : 1; }\n")
   check_c_source_compiles("${xwm_probe_source}" ${found})
   set(CMAKE_REQUIRED_QUIET FALSE)
   unset(CMAKE_REQUIRED_LIBRARIES)
endmacro()

############################################################################
# Check if _XOPEN_SOURCE should be defined.
############################################################################
set(CMAKE_REQUIRED_INCLUDES "")
set(CMAKE_REQUIRED_QUIET TRUE)
check_c_source_compiles([=[
#define _XOPEN_SOURCE 600L
#include <unistd.h>
int main(void) { return 0; }
]=] USE_XOPEN_SOURCE)
set(CMAKE_REQUIRED_QUIET FALSE)

if(USE_XOPEN_SOURCE)
   # _XOPEN_SOURCE_EXTENDED and __EXTENSIONS__ are needed on IRIX 6.2 and
   # Solaris 2.5.1 so that struct timeval is declared.
   set(_XOPEN_SOURCE_VALUE 600L)
   set(_XOPEN_SOURCE_EXTENDED_VALUE 1)
   set(__EXTENSIONS___VALUE 1)
endif()

############################################################################
# Check for X11.
############################################################################
if(PKG_CONFIG_FOUND)
   pkg_check_modules(X11 x11)
endif()
if(NOT X11_FOUND)
   find_path(X11_INCLUDE_DIR NAMES X11/Xlib.h
      PATHS /usr/X11R6/include /usr/openwin/include)
   find_library(X11_LIBRARY NAMES X11
      PATHS /usr/X11R6/lib /usr/openwin/lib)
   if(X11_INCLUDE_DIR AND X11_LIBRARY)
      set(X11_FOUND TRUE)
      set(X11_INCLUDE_DIRS ${X11_INCLUDE_DIR})
      set(X11_LIBRARIES ${X11_LIBRARY})
   endif()
endif()
if(NOT X11_FOUND)
   message(FATAL_ERROR "Could not find X11")
endif()

set(X11_INCLUDES ${X11_INCLUDE_DIRS})
set(XWM_LIBRARIES ${X11_LIBRARIES})
set(CMAKE_REQUIRED_INCLUDES ${X11_INCLUDES})
set(CMAKE_REQUIRED_LIBRARIES ${X11_LIBRARIES})

check_symbol_exists(Xutf8TextPropertyToTextList "X11/Xlib.h;X11/Xutil.h"
   HAVE_XUTF8)
unset(CMAKE_REQUIRED_LIBRARIES)
if(HAVE_XUTF8)
   set(USE_XUTF8 TRUE)
else()
   message(WARNING "Xutf8TextPropertyToTextList not found in libX11")
endif()

############################################################################
# Check for necessary include files and functions.
############################################################################
foreach(header stdarg.h stdio.h stdlib.h ctype.h alloca.h sys/select.h
      signal.h unistd.h time.h sys/wait.h sys/time.h langinfo.h iconv.h
      locale.h libintl.h)
   string(TOUPPER ${header} var)
   string(REPLACE "." "_" var ${var})
   string(REPLACE "/" "_" var ${var})
   check_include_file(${header} HAVE_${var})
   if(NOT HAVE_${var} AND var MATCHES "^(STDARG|STDIO|STDLIB|CTYPE)_H$")
      message(FATAL_ERROR "necessary header file ${header} not found")
   endif()
endforeach()

check_include_file(X11/Xlib.h HAVE_X11_XLIB_H)
foreach(header X11/Xutil.h X11/cursorfont.h X11/Xproto.h X11/Xatom.h
      X11/keysym.h X11/Xresource.h)
   string(TOUPPER ${header} var)
   string(REPLACE "." "_" var ${var})
   string(REPLACE "/" "_" var ${var})
   check_include_file(${header} HAVE_${var}
      INCLUDES "#include <X11/Xlib.h>\n")
endforeach()

check_function_exists(unsetenv HAVE_UNSETENV)
check_function_exists(putenv HAVE_PUTENV)
check_function_exists(setlocale HAVE_SETLOCALE)

set(CMAKE_REQUIRED_INCLUDES "")
check_c_source_compiles([=[
#include <stdlib.h>
int main(void) { int x = *(int *) alloca(sizeof(int)); return x ? 1 : 0; }
]=] HAVE_ALLOCA)
set(CMAKE_REQUIRED_INCLUDES ${X11_INCLUDES})

############################################################################
# Check if Cairo and librsvg support was requested and available (SVG).
############################################################################
set(enable_cairo FALSE)
set(enable_rsvg FALSE)
if(ENABLE_ICONS AND ENABLE_CAIRO AND ENABLE_RSVG)
   xwm_find(CAIRO cairo cairo.h cairo)
   xwm_find(RSVG librsvg-2.0 librsvg/rsvg.h rsvg-2)
   if(CAIRO_FOUND AND RSVG_FOUND)
      xwm_probe(librsvg/rsvg.h rsvg_handle_render_cairo HAVE_RSVG
         "${RSVG_INCLUDE_DIRS};${CAIRO_INCLUDE_DIRS}"
         "${RSVG_LIBRARIES};${CAIRO_LIBRARIES}")
      if(HAVE_RSVG)
         set(enable_cairo TRUE)
         set(enable_rsvg TRUE)
         set(USE_CAIRO TRUE)
         set(USE_RSVG TRUE)
         list(APPEND XWM_LIBRARIES ${RSVG_LIBRARIES} ${CAIRO_LIBRARIES})
         list(APPEND XWM_LINK_DIRS ${RSVG_LIBRARY_DIRS} ${CAIRO_LIBRARY_DIRS})
         list(APPEND X11_INCLUDES ${RSVG_INCLUDE_DIRS} ${CAIRO_INCLUDE_DIRS})
      else()
         message(WARNING "unable to use rsvg, rsvg support disabled")
      endif()
   endif()
endif()

############################################################################
# Check if PNG support was requested and available.
############################################################################
set(enable_png FALSE)
if(ENABLE_ICONS AND ENABLE_PNG)
   xwm_find(PNG libpng png.h png)
   if(PNG_FOUND)
      xwm_probe(png.h png_read_image HAVE_PNG_LIB "${PNG_INCLUDE_DIRS}"
         "${PNG_LIBRARIES};z;m")
      if(HAVE_PNG_LIB)
         set(enable_png TRUE)
         set(USE_PNG TRUE)
         list(APPEND XWM_LIBRARIES ${PNG_LIBRARIES} z m)
         list(APPEND XWM_LINK_DIRS ${PNG_LIBRARY_DIRS})
         list(APPEND X11_INCLUDES ${PNG_INCLUDE_DIRS})
      else()
         message(WARNING "unable to use libpng, PNG support disabled")
      endif()
   endif()
endif()

############################################################################
# Check if JPEG support was requested and available.
############################################################################
set(enable_jpeg FALSE)
if(ENABLE_ICONS AND ENABLE_JPEG)
   xwm_find(JPEG libjpeg jpeglib.h jpeg)
   if(JPEG_FOUND)
      xwm_probe("stddef.h;stdio.h;jpeglib.h" jpeg_start_decompress HAVE_JPEG_LIB
         "${JPEG_INCLUDE_DIRS}" "${JPEG_LIBRARIES}")
      if(HAVE_JPEG_LIB)
         set(enable_jpeg TRUE)
         set(USE_JPEG TRUE)
         list(APPEND XWM_LIBRARIES ${JPEG_LIBRARIES})
         list(APPEND XWM_LINK_DIRS ${JPEG_LIBRARY_DIRS})
         list(APPEND X11_INCLUDES ${JPEG_INCLUDE_DIRS})
      else()
         message(WARNING "unable to use libjpeg, JPEG support disabled")
      endif()
   endif()
endif()

############################################################################
# Check if XFT support was requested and available.
############################################################################
set(enable_xft FALSE)
if(ENABLE_XFT)
   xwm_find(XFT xft X11/Xft/Xft.h Xft)
   if(XFT_FOUND)
      xwm_probe(X11/Xft/Xft.h XftFontOpenName HAVE_XFT_LIB
         "${XFT_INCLUDE_DIRS}" "${XFT_LIBRARIES}")
      if(HAVE_XFT_LIB)
         set(enable_xft TRUE)
         set(USE_XFT TRUE)
         list(APPEND XWM_LIBRARIES ${XFT_LIBRARIES})
         list(APPEND XWM_LINK_DIRS ${XFT_LIBRARY_DIRS})
         list(APPEND X11_INCLUDES ${XFT_INCLUDE_DIRS})
         set(CMAKE_REQUIRED_INCLUDES ${X11_INCLUDES})
         check_include_file(ft2build.h HAVE_FT2BUILD_H)
      endif()
   endif()
   if(NOT enable_xft)
      message(WARNING "unable to use Xft")
   endif()
endif()

############################################################################
# Check if support for the XRENDER extension was requested and available.
############################################################################
set(enable_xrender FALSE)
if(ENABLE_XRENDER)
   set(CMAKE_REQUIRED_INCLUDES ${X11_INCLUDES})
   check_include_file(X11/extensions/Xrender.h HAVE_X11_EXTENSIONS_XRENDER_H
      INCLUDES "#include <X11/Xlib.h>\n")
   if(HAVE_X11_EXTENSIONS_XRENDER_H)
      xwm_find(XRENDER xrender X11/extensions/Xrender.h Xrender)
      if(XRENDER_FOUND)
         xwm_probe(X11/extensions/Xrender.h XRenderComposite HAVE_XRENDER_LIB
            "${XRENDER_INCLUDE_DIRS}" "${XRENDER_LIBRARIES}")
         if(HAVE_XRENDER_LIB)
            set(enable_xrender TRUE)
            set(USE_XRENDER TRUE)
            list(APPEND XWM_LIBRARIES ${XRENDER_LIBRARIES})
            list(APPEND XWM_LINK_DIRS ${XRENDER_LIBRARY_DIRS})
            list(APPEND X11_INCLUDES ${XRENDER_INCLUDE_DIRS})
         endif()
      endif()
   endif()
   if(NOT enable_xrender)
      message(WARNING "unable to use the XRender extension")
   endif()
endif()

############################################################################
# Gettext/NLS support and iconv (AM_ICONV + AM_GNU_GETTEXT equivalent).
############################################################################
if(ENABLE_NLS)
   find_package(Intl QUIET)
   if(Intl_FOUND)
      set(CMAKE_REQUIRED_LIBRARIES ${INTL_LIBRARIES})
      set(CMAKE_REQUIRED_INCLUDES ${INTL_INCLUDE_DIRS})
   else()
      set(CMAKE_REQUIRED_LIBRARIES "")
      set(CMAKE_REQUIRED_INCLUDES "")
   endif()
   check_function_exists(gettext HAVE_GETTEXT)
   unset(CMAKE_REQUIRED_LIBRARIES)
   unset(CMAKE_REQUIRED_INCLUDES)
   if(HAVE_GETTEXT AND NOT HAVE_LIBINTL_H)
      set(HAVE_GETTEXT FALSE)
   endif()
   if(NOT HAVE_GETTEXT)
      message(WARNING "unable to use gettext, NLS support disabled")
   endif()
endif()
if(HAVE_GETTEXT)
   set(ENABLE_NLS TRUE)
   if(INTL_LIBRARIES)
      list(APPEND XWM_LIBRARIES ${INTL_LIBRARIES})
   endif()
else()
   set(ENABLE_NLS FALSE)
endif()

# iconv: provided by libc or by libiconv (-liconv); ICONV_CONST is "const"
# when iconv(3) insists on a const inbuf argument (libiconv).
set(ICONV_CONST "")
set(ICONV_LIBS "")
if(HAVE_ICONV_H)
   set(CMAKE_REQUIRED_LIBRARIES "")
   check_function_exists(iconv_open HAVE_ICONV_OPEN)
   if(NOT HAVE_ICONV_OPEN)
      find_library(ICONV_LIBRARY iconv)
      if(ICONV_LIBRARY)
         set(CMAKE_REQUIRED_LIBRARIES ${ICONV_LIBRARY})
         check_function_exists(iconv_open HAVE_ICONV_OPEN_LIBICONV)
         if(HAVE_ICONV_OPEN_LIBICONV)
            set(ICONV_LIBS ${ICONV_LIBRARY})
         endif()
      endif()
   endif()
   unset(CMAKE_REQUIRED_LIBRARIES)
   if(HAVE_ICONV_OPEN OR ICONV_LIBS)
      set(USE_ICONV TRUE)
      set(ENABLE_ICONV TRUE)
      if(ICONV_LIBS)
         list(APPEND XWM_LIBRARIES ${ICONV_LIBS})
      endif()
      # Does iconv(3) take a const inbuf pointer?  Only one of the two
      # variants below compiles (with -Werror) for a given libc/libiconv.
      set(CMAKE_REQUIRED_LIBRARIES ${ICONV_LIBS})
      set(CMAKE_REQUIRED_FLAGS "-Werror")
      check_c_source_compiles([=[
#include <iconv.h>
#include <stddef.h>
int main(void) {
   char *inbuf = 0; size_t inleft = 0; char *outbuf = 0; size_t outleft = 0;
   return (int) iconv((iconv_t) 0, &inbuf, &inleft, &outbuf, &outleft);
}
]=] ICONV_INBUF_NOT_CONST)
      if(NOT ICONV_INBUF_NOT_CONST)
         check_c_source_compiles([=[
#include <iconv.h>
#include <stddef.h>
int main(void) {
   const char *inbuf = 0; size_t inleft = 0; char *outbuf = 0; size_t outleft = 0;
   return (int) iconv((iconv_t) 0, &inbuf, &inleft, &outbuf, &outleft);
}
]=] ICONV_INBUF_CONST)
         if(ICONV_INBUF_CONST)
            set(ICONV_CONST "const")
         endif()
      endif()
      set(CMAKE_REQUIRED_FLAGS "")
      unset(CMAKE_REQUIRED_LIBRARIES)
   endif()
endif()

############################################################################
# Check if Pango support was requested and available (requires Xft).
############################################################################
set(enable_pango FALSE)
if(ENABLE_PANGO)
   if(NOT enable_xft)
      message(WARNING "xft required for pango support; disabling pango")
   else()
      xwm_find(PANGO pangoxft pango/pangoxft.h pango-1.0)
      if(PANGO_FOUND)
         xwm_probe(pango/pangoxft.h pango_xft_get_context HAVE_PANGO_LIB
            "${PANGO_INCLUDE_DIRS};${XFT_INCLUDE_DIRS}"
            "${PANGO_LIBRARIES};${XFT_LIBRARIES}")
         if(HAVE_PANGO_LIB)
            set(enable_pango TRUE)
            set(USE_PANGO TRUE)
            list(APPEND XWM_LIBRARIES ${PANGO_LIBRARIES})
            list(APPEND XWM_LINK_DIRS ${PANGO_LIBRARY_DIRS})
            list(APPEND X11_INCLUDES ${PANGO_INCLUDE_DIRS})
         endif()
      endif()
      if(NOT enable_pango)
         message(WARNING "unable to use Pango")
      endif()
   endif()
endif()

############################################################################
# Check if XPM support was requested and available.
############################################################################
set(enable_xpm FALSE)
if(ENABLE_ICONS AND ENABLE_XPM)
   set(CMAKE_REQUIRED_INCLUDES ${X11_INCLUDES})
   check_include_file(X11/xpm.h HAVE_X11_XPM_H INCLUDES "#include <X11/X.h>\n")
   if(HAVE_X11_XPM_H)
      xwm_find(XPM xpm X11/xpm.h Xpm)
      if(XPM_FOUND)
         xwm_probe(X11/xpm.h XpmReadFileToImage HAVE_XPM_LIB
            "${XPM_INCLUDE_DIRS}" "${XPM_LIBRARIES}")
         if(HAVE_XPM_LIB)
            set(enable_xpm TRUE)
            set(USE_XPM TRUE)
            list(APPEND XWM_LIBRARIES ${XPM_LIBRARIES})
            list(APPEND XWM_LINK_DIRS ${XPM_LIBRARY_DIRS})
            list(APPEND X11_INCLUDES ${XPM_INCLUDE_DIRS})
         else()
            message(WARNING "unable to use libXpm")
         endif()
      endif()
   else()
      message(WARNING "unable to use X11/xpm.h")
   endif()
endif()

############################################################################
# Check if XBM support was requested and available.
############################################################################
set(enable_xbm FALSE)
if(ENABLE_ICONS AND ENABLE_XBM)
   xwm_probe(X11/Xlib.h XReadBitmapFileData HAVE_XBM "" "")
   if(HAVE_XBM)
      set(enable_xbm TRUE)
      set(USE_XBM TRUE)
   else()
      message(WARNING "unable to use XBM images")
   endif()
endif()

############################################################################
# Check if support for the shape extension was requested and available.
############################################################################
set(enable_shape FALSE)
if(ENABLE_SHAPE)
   xwm_find(XEXT xext X11/extensions/shape.h Xext)
   if(XEXT_FOUND)
      xwm_probe(X11/extensions/shape.h XShapeCombineRectangles HAVE_SHAPE ""
         "${XEXT_LIBRARIES}")
   endif()
   if(HAVE_SHAPE)
      set(enable_shape TRUE)
      set(USE_SHAPE TRUE)
      list(APPEND XWM_LIBRARIES ${XEXT_LIBRARIES})
      list(APPEND XWM_LINK_DIRS ${XEXT_LIBRARY_DIRS})
   else()
      message(WARNING "unable to use the X shape extension")
   endif()
endif()

############################################################################
# Check if Xmu support was requested and available.
############################################################################
set(enable_xmu FALSE)
if(ENABLE_XMU)
   xwm_find(XMU xmu X11/Xmu/Xmu.h Xmu)
   if(XMU_FOUND)
      xwm_probe(X11/Xmu/Xmu.h XmuDrawRoundedRectangle HAVE_XMU
         "${XMU_INCLUDE_DIRS}" "${XMU_LIBRARIES}")
      if(HAVE_XMU)
         set(enable_xmu TRUE)
         set(USE_XMU TRUE)
         list(APPEND XWM_LIBRARIES ${XMU_LIBRARIES})
         list(APPEND XWM_LINK_DIRS ${XMU_LIBRARY_DIRS})
         list(APPEND X11_INCLUDES ${XMU_INCLUDE_DIRS})
      endif()
   endif()
   if(NOT enable_xmu)
      message(WARNING "unable to use Xmu")
   endif()
endif()

############################################################################
# Check if Xinerama support was requested and available.
############################################################################
set(enable_xinerama FALSE)
if(ENABLE_XINERAMA)
   xwm_find(XINERAMA xinerama X11/extensions/Xinerama.h Xinerama)
   if(XINERAMA_FOUND)
      xwm_probe(X11/extensions/Xinerama.h XineramaQueryExtension
         HAVE_XINERAMA "${XINERAMA_INCLUDE_DIRS}" "${XINERAMA_LIBRARIES}")
      if(HAVE_XINERAMA)
         set(enable_xinerama TRUE)
         set(USE_XINERAMA TRUE)
         list(APPEND XWM_LIBRARIES ${XINERAMA_LIBRARIES})
         list(APPEND XWM_LINK_DIRS ${XINERAMA_LIBRARY_DIRS})
         list(APPEND X11_INCLUDES ${XINERAMA_INCLUDE_DIRS})
      endif()
   endif()
   if(NOT enable_xinerama)
      message(WARNING "unable to use Xinerama")
   endif()
endif()

############################################################################
# Check if PAM support (the screen lock) was requested and available.
############################################################################
set(enable_pam FALSE)
if(ENABLE_PAM)
   xwm_find(PAM pam security/pam_appl.h pam)
   if(PAM_FOUND)
      xwm_probe(security/pam_appl.h pam_start HAVE_PAM_LIB
         "${PAM_INCLUDE_DIRS}" "${PAM_LIBRARIES}")
      if(HAVE_PAM_LIB)
         set(enable_pam TRUE)
         set(USE_PAM TRUE)
         list(APPEND XWM_LIBRARIES ${PAM_LIBRARIES})
         list(APPEND XWM_LINK_DIRS ${PAM_LIBRARY_DIRS})
      endif()
   endif()
   if(NOT enable_pam)
      message(WARNING "unable to use PAM, screen lock disabled")
   endif()
endif()
if(NOT enable_pam)
   set(DISABLE_LOCK TRUE)
endif()

############################################################################
# Confirm dialogs and debug mode.
############################################################################
set(enable_confirm ${ENABLE_CONFIRM})
if(NOT ENABLE_CONFIRM)
   set(DISABLE_CONFIRM TRUE)
endif()
set(enable_debug ${ENABLE_DEBUG})

if(ENABLE_ICONS)
   set(USE_ICONS TRUE)
endif()

############################################################################
# Paths and defines used by the sources.
############################################################################
set(SYSTEM_CONFIG "${CMAKE_INSTALL_FULL_SYSCONFDIR}/xdg/xwm/rc.xml")
if(ENABLE_NLS)
   set(LOCALEDIR "${CMAKE_INSTALL_FULL_LOCALEDIR}")
endif()
if(ENABLE_DEBUG)
   set(DEBUG TRUE)
endif()

configure_file(${CMAKE_CURRENT_SOURCE_DIR}/config.h.in
   ${CMAKE_CURRENT_BINARY_DIR}/config.h)

############################################################################
# The XWM executable (formerly src/Makefile.am).
############################################################################
set(XWM_SOURCES
   src/action.c src/background.c src/binding.c src/border.c src/button.c
   src/appsbutton.c
   src/client.c src/clientlist.c src/clock.c src/color.c src/command.c
   src/confirm.c src/cursor.c src/debug.c src/default.c src/desktop.c
   src/dock.c src/event.c src/error.c src/font.c src/grab.c src/gradient.c
   src/group.c src/help.c src/hint.c src/icon.c src/image.c src/lex.c
   src/lock.c src/main.c src/match.c src/menu.c src/misc.c src/move.c src/outline.c
   src/pager.c src/parse.c src/place.c src/popup.c src/render.c
   src/resize.c src/rootmenu.c src/screen.c src/settings.c src/spacer.c
   src/swallow.c src/taskbar.c src/timing.c src/tray.c src/traybutton.c
   src/winmenu.c)

add_executable(xwm ${XWM_SOURCES})
target_include_directories(xwm PRIVATE
   ${CMAKE_CURRENT_BINARY_DIR} ${X11_INCLUDES})
list(REMOVE_DUPLICATES XWM_LINK_DIRS)
target_link_directories(xwm PRIVATE ${XWM_LINK_DIRS})
target_link_libraries(xwm PRIVATE ${XWM_LIBRARIES})
if(ENABLE_DEBUG)
   target_compile_options(xwm PRIVATE -Wall -g)
endif()

install(TARGETS xwm RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

############################################################################
# Translations (formerly po/Makefile.in in).
############################################################################
set(USE_GETTEXT_TOOLS FALSE)
if(ENABLE_NLS)
   find_program(MSGFMT msgfmt)
   if(MSGFMT)
      set(USE_GETTEXT_TOOLS TRUE)
   else()
      message(WARNING "msgfmt not found, catalog files will not be built")
   endif()
endif()
if(USE_GETTEXT_TOOLS)
   set(XWM_LINGUAS "")
   file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/po/LINGUAS xwm_linguas_raw)
   foreach(entry ${xwm_linguas_raw})
      string(STRIP "${entry}" entry)
      if(entry AND NOT entry MATCHES "^#")
         list(APPEND XWM_LINGUAS ${entry})
      endif()
   endforeach()
   set(XWM_CATALOGS "")
   foreach(lang ${XWM_LINGUAS})
      set(mo ${CMAKE_CURRENT_BINARY_DIR}/po/xwm-${lang}.mo)
      add_custom_command(OUTPUT ${mo}
         COMMAND ${CMAKE_COMMAND} -E make_directory
            ${CMAKE_CURRENT_BINARY_DIR}/po
         COMMAND ${MSGFMT} -c -o ${mo}
            ${CMAKE_CURRENT_SOURCE_DIR}/po/${lang}.po
         DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/po/${lang}.po)
      list(APPEND XWM_CATALOGS ${mo})
      install(FILES ${mo} RENAME xwm.mo
         DESTINATION ${CMAKE_INSTALL_LOCALEDIR}/${lang}/LC_MESSAGES)
   endforeach()
   add_custom_target(translations ALL DEPENDS ${XWM_CATALOGS})
endif()

############################################################################
# Data files, menu entry, icons and man page
# (formerly data/Makefile.am and contrib/Makefile.am).
############################################################################
if(DEFINED ENV{SOURCE_DATE_EPOCH})
   execute_process(COMMAND date -u -d "@$ENV{SOURCE_DATE_EPOCH}" +%Y-%m-%d
      OUTPUT_VARIABLE DATE OUTPUT_STRIP_TRAILING_WHITESPACE)
else()
   string(TIMESTAMP DATE "%Y-%m-%d" UTC)
endif()
set(VERSION ${PROJECT_VERSION})
configure_file(data/xwm.1.in ${CMAKE_CURRENT_BINARY_DIR}/xwm.1 @ONLY)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/xwm.1
   DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
install(FILES data/example.xwmrc RENAME rc.xml
   DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/xdg/xwm)
install(PROGRAMS data/autostart
   DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/xdg/xwm)
install(FILES data/xwm.desktop
   DESTINATION ${CMAKE_INSTALL_DATADIR}/xsessions)
install(PROGRAMS data/x-file-manager data/x-editor
   DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES contrib/xwm.png contrib/shutdown.png
   DESTINATION ${CMAKE_INSTALL_DATADIR}/pixmaps)
install(FILES contrib/xwm-default-starry-wallpaper.png
   DESTINATION ${CMAKE_INSTALL_DATADIR}/backgrounds)

############################################################################
# Uninstall target (the old "make uninstall").
############################################################################
configure_file(cmake_uninstall.cmake.in
   ${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake @ONLY)
add_custom_target(uninstall
   COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake)

############################################################################
# Create the source tarball (formerly "make tarball", the old "make dist").
############################################################################
set(CPACK_PACKAGE_NAME ${PROJECT_NAME})
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_SOURCE_GENERATOR "TXZ")
set(CPACK_SOURCE_IGNORE_FILES "/\\\\.git/;/build/;/cmake_install")
include(CPack)

############################################################################
# Display the status.
############################################################################
message(STATUS "Compiler:      ${CMAKE_C_COMPILER}")
message(STATUS "")
message(STATUS "Options")
message(STATUS "")
message(STATUS "    Confirm:  ${enable_confirm}")
message(STATUS "    Icon:     ${ENABLE_ICONS}")
message(STATUS "    Cairo:    ${enable_cairo}")
message(STATUS "    RSVG:     ${enable_rsvg}")
message(STATUS "    PNG:      ${enable_png}")
message(STATUS "    JPEG:     ${enable_jpeg}")
message(STATUS "    XBM:      ${enable_xbm}")
message(STATUS "    XPM:      ${enable_xpm}")
message(STATUS "    XFT:      ${enable_xft}")
message(STATUS "    XRender:  ${enable_xrender}")
message(STATUS "    Pango:    ${enable_pango}")
message(STATUS "    Shape:    ${enable_shape}")
message(STATUS "    Xmu:      ${enable_xmu}")
message(STATUS "    Xinerama: ${enable_xinerama}")
message(STATUS "    PAM:      ${enable_pam}")
message(STATUS "    NLS:      ${ENABLE_NLS}")
message(STATUS "    Debug:    ${enable_debug}")
message(STATUS "")
