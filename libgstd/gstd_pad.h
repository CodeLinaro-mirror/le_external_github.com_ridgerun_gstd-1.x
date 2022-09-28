/*
 * Copyright (c) 2023 Qualcomm Innovation Center, Inc. All rights reserved.
 * SPDX-License-Identifier: GPL-2.0
 */
#ifndef __GSTD_PAD_H__
#define __GSTD_PAD_H__

#include <glib-object.h>

#include "gstd_object.h"

G_BEGIN_DECLS
/*
 * Type declaration.
 */
#define GSTD_TYPE_PAD \
  (gstd_pad_get_type())
#define GSTD_PAD(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST((obj), GSTD_TYPE_PAD, GstdPad))
#define GSTD_PAD_CLASS(klass) \
  (G_TYPE_CHECK_CLASS_CAST((klass), GSTD_TYPE_PAD, GstdPadClass))
#define GSTD_IS_PAD(obj) \
  (G_TYPE_CHECK_INSTANCE_TYPE((obj), GSTD_TYPE_PAD))
#define GSTD_IS_PAD_CLASS(klass) \
  (G_TYPE_CHECK_CLASS_TYPE((klass), GSTD_TYPE_PAD))
#define GSTD_PAD_GET_CLASS(obj) \
  (G_TYPE_INSTANCE_GET_CLASS((obj), GSTD_TYPE_PAD, GstdPadClass))
typedef struct _GstdPad GstdPad;
typedef struct _GstdPadClass GstdPadClass;
GType gstd_pad_get_type(void);

G_END_DECLS
#endif // __GSTD_PAD_H__
