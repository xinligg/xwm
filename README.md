XWM (X light Window Manager)
==============================================================================

XWM is a light-weight window manager for the X11 Window System.

Requirements
------------------------------------------------------------------------------
To build XWM you will need a C compiler (gcc works), X11, and the
"development headers" for X11 and Xlib.
If available and not disabled at compile time, XWM will also use
the following libraries:

 - cairo and librsvg2 for SVG icons and backgrounds.
 - fribidi for bi-directional text support.
 - libjpeg for JPEG icons and backgrounds.
 - libpng for PNG icons and backgrounds.
 - libXext for the shape extension.
 - libXrender for the render extension.
 - libXmu for rounded corners.
 - libXft for anti-aliased and true type fonts.
 - libXinerama for multiple head support.
 - libXpm for XPM icons and backgrounds.

Installation
------------------------------------------------------------------------------

  1. Run "cmake -S . -B build -DCMAKE_BUILD_TYPE=Release" to configure the
     build.  Run "cmake -LH build" to list the available feature options
     (e.g. "-DENABLE_PANGO=OFF").
  2. Run "cmake --build build" to build XWM.
  3. Run "cmake --install build" to install XWM.  Depending on where you are
     installing XWM, you may need to perform this step as root
     ("sudo cmake --install build").

Arch Linux
------------------------------------------------------------------------------

Installation via [AUR](https://aur.archlinux.org/packages/xwm-git) or [self-sourcing](https://github.com/taotieren/aur-repo)

```bash
yay -Syu xwm-git
```

License
------------------------------------------------------------------------------
See LICENSE for GPLv2 license information.
