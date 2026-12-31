/*
 * rdcuver.h - the package version (design record 0048, section 10.1).
 * One constant, so that Setup, the uninstaller and scripts/rdcu-dist.py,
 * which names the download after it, cannot disagree. The four numbers are
 * the same version for the compare of an installed one: most significant
 * first, each unsigned. Change all five lines together.
 */
#ifndef RDCUVER_H
#define RDCUVER_H

#define RDCU_PKG_VERSION "0.1.2.0"
#define RDCU_PKG_V1 0
#define RDCU_PKG_V2 1
#define RDCU_PKG_V3 2
#define RDCU_PKG_V4 0

#endif
