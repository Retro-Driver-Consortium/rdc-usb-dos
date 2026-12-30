/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stddef.h>
#include "core.h"
#include "rdchplat-layout.h"

typedef char platform_cb_size_mismatch[
    sizeof(struct wincb) == WIN_CBSIZE ? 1 : -1];
typedef char platform_cb_opts2_offset_mismatch[
    offsetof(struct wincb, opts2) == PLAT_CB_OPTS2 ? 1 : -1];
