/* rdcutitl.h - the titles of this repository's programs: "RDC <program> <version>", the
   same name on every system, the version from src/installer/rdcuver.h alone. A main window
   takes its title from here, and so does a message box a program shows under its own name;
   scripts/check-titles.py holds the programs to it. Written new in rdc-usb-dos; no Windows
   header is needed. */
#ifndef RDCUTITL_H
#define RDCUTITL_H

#include "../installer/rdcuver.h"

#define RDCU_TITLE_TREE   "RDC USB Tree " RDCU_PKG_VERSION
#define RDCU_TITLE_CAMERA "RDC Camera Viewer " RDCU_PKG_VERSION
#define RDCU_TITLE_MIXER  "RDC USB Volume Control " RDCU_PKG_VERSION
#define RDCU_TITLE_WHEEL  "RDC USB Wheel Helper " RDCU_PKG_VERSION
#define RDCU_TITLE_COMM   "RDC COMM Test " RDCU_PKG_VERSION

#endif
