/*
 * Copyright (c) 2023 Qualcomm Innovation Center, Inc. All rights reserved.
 * SPDX-License-Identifier: GPL-2.0
 */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <gio/gunixsocketaddress.h>
#include <json-glib/json-glib.h>

#include "gstd_pad.h"
#include "gstd_element.h"
#include "gstd_iformatter.h"
#include "gstd_json_builder.h"
#include "gstd_socket.h"

/* Gstd Pad debugging category */
GST_DEBUG_CATEGORY_STATIC(gstd_pad_debug);
#define GST_CAT_DEFAULT gstd_pad_debug

#define GSTD_DEBUG_DEFAULT_LEVEL GST_LEVEL_INFO

#define DEFAULT_PROP_TARGET NULL
#define DEFAULT_PROP_PSPEC NULL

enum
{
  PROP_TARGET = 1,
  PROP_PSPEC,
  N_PROPERTIES
};

/**
 * GstdPad:
 * A wrapper for the conventional pad
 */
struct pad_probe
{
  gchar *type;
  gchar *socket_path;
  gboolean installed;
  GSocketConnection *s_con;
  guint buf_counter;
};

struct _GstdPad
{
  GstdObject parent;

  GParamSpec *pspec;
  GObject *target;
  // TODO: need have an array of probes
  struct pad_probe probe;
};

struct _GstdPadClass
{
  GstdObjectClass parent_class;
};

G_DEFINE_TYPE(GstdPad, gstd_pad, GSTD_TYPE_OBJECT);

static void gstd_pad_dispose(GObject *);
static GstdReturnCode gstd_pad_update_default(GstdObject *object,
                                              const gchar *arg);
static void gstd_pad_get_property(GObject *, guint, GValue *, GParamSpec *);
static void gstd_pad_set_property(GObject *, guint, const GValue *,
                                  GParamSpec *);

static void
gstd_pad_class_init(GstdPadClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS(klass);
  GstdObjectClass *gstdc = GSTD_OBJECT_CLASS(klass);
  guint debug_color;
  GParamSpec *properties[N_PROPERTIES] = {
      NULL,
  };

  gstdc->update = GST_DEBUG_FUNCPTR(gstd_pad_update_default);
  object_class->set_property = gstd_pad_set_property;
  object_class->get_property = gstd_pad_get_property;
  object_class->dispose = gstd_pad_dispose;

  properties[PROP_TARGET] =
      g_param_spec_object("target",
                          "Target",
                          "The target object owning the pad",
                          G_TYPE_OBJECT,
                          G_PARAM_READWRITE |
                              G_PARAM_CONSTRUCT_ONLY | G_PARAM_STATIC_STRINGS | GSTD_PARAM_READ);

  properties[PROP_PSPEC] =
      g_param_spec_pointer("pspec",
                           "Pad Specification",
                           "The property meta-specification associated with the pad",
                           G_PARAM_READWRITE |
                               G_PARAM_CONSTRUCT_ONLY | G_PARAM_STATIC_STRINGS | GSTD_PARAM_READ);
  g_object_class_install_properties(object_class, N_PROPERTIES, properties);

  /* Initialize debug category with nice colors */
  debug_color = GST_DEBUG_FG_BLACK | GST_DEBUG_BOLD | GST_DEBUG_BG_WHITE;
  GST_DEBUG_CATEGORY_INIT(gstd_pad_debug, "gstdpad", debug_color,
                          "Gstd Pad category");
}

static void
gstd_pad_init(GstdPad *self)
{
  GST_INFO_OBJECT(self, "Initializing pad");
  self->target = DEFAULT_PROP_TARGET;
  self->pspec = DEFAULT_PROP_PSPEC;
  self->probe.installed = FALSE;
}

static void
gstd_pad_dispose(GObject *object)
{
  GstdPad *self = GSTD_PAD(object);
  GST_INFO_OBJECT(self, "Disposing pad");

  if (self->target)
  {
    g_object_unref(self->target);
    self->target = NULL;
  }

  G_OBJECT_CLASS(gstd_pad_parent_class)->dispose(object);
}

static void
gstd_pad_get_property(GObject *object,
                      guint property_id, GValue *value, GParamSpec *pspec)
{
  GstdPad *self = GSTD_PAD(object);

  switch (property_id)
  {
  case PROP_TARGET:
    GST_OBJECT_LOCK(self);
    GST_DEBUG_OBJECT(self, "Returning pad owner %p (%s)", self->target,
                     GST_OBJECT_NAME(self->target));
    g_value_set_object(value, self->target);
    GST_OBJECT_UNLOCK(self);
    break;
  case PROP_PSPEC:
    GST_DEBUG_OBJECT(self, "Returning pad spec %p", self->pspec);
    g_value_set_pointer(value, self->pspec);
    break;
  default:
    /* We don't have any other pad... */
    G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, pspec);
    break;
  }
}

static void
gstd_pad_set_property(GObject *object,
                      guint property_id, const GValue *value, GParamSpec *pspec)
{
  GstdPad *self = GSTD_PAD(object);

  switch (property_id)
  {
  case PROP_TARGET:
    GST_OBJECT_LOCK(self);
    if (self->target)
      g_object_unref(self->target);
    self->target = g_value_dup_object(value);
    GST_DEBUG_OBJECT(self, "Setting pad owner %p (%s)", self->target,
                     GST_OBJECT_NAME(self->target));
    GST_OBJECT_UNLOCK(self);
    break;
  case PROP_PSPEC:
    self->pspec = g_value_get_pointer(value);
    GST_DEBUG_OBJECT(self, "Setting property spec %p", self->pspec);
    break;
  default:
    /* We don't have any other pad... */
    G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, pspec);
    break;
  }
}

static gboolean connect_socket(GstdPad *self)
{
  GSocketClient *wclient;
  g_autoptr(GSocketAddress) socket_address = NULL;
  g_autoptr(GError) err = NULL;
  wclient = g_socket_client_new();
  g_socket_client_set_family(wclient, G_SOCKET_FAMILY_UNIX);
  socket_address = g_unix_socket_address_new(self->probe.socket_path);
  if (!socket_address)
  {
    GST_DEBUG_OBJECT(self, "socket address not created");
    return FALSE;
  }
  self->probe.s_con = g_socket_client_connect(wclient,
                                              (GSocketConnectable *)socket_address, NULL, &err);
  GST_DEBUG_OBJECT(self, "returned from client connect");
  if (err)
  {
    GST_ERROR_OBJECT(self, "socket connect error: %s", err->message);
    return FALSE;
  }
  return TRUE;
}

static GstPadProbeReturn
handle_probe(GstdPad *self, GstPadProbeType type, const void *buffer, gsize count)
{
  GstPadProbeReturn ret = GST_PAD_PROBE_OK;
  if (
      (type & GST_PAD_PROBE_TYPE_BLOCK) || (type & GST_PAD_PROBE_TYPE_IDLE) || (type & GST_PAD_PROBE_TYPE_BUFFER))
  {
    // filling the default return value
    ret = GST_PAD_PROBE_PASS;
  }
  if (!self->probe.s_con)
  {
    if (!connect_socket(self))
    {
      GST_DEBUG_OBJECT(self, "Returning from probe with default value");
      return ret;
    }
  }
  GOutputStream *ostream;
  GST_DEBUG_OBJECT(self, "Getting the write stream handle");
  ostream = g_io_stream_get_output_stream(G_IO_STREAM(self->probe.s_con));
  GST_DEBUG_OBJECT(self, "before socket write");
  gint read = g_output_stream_write(ostream, buffer, count, NULL, NULL);
  GST_DEBUG_OBJECT(self, "after socket write");
  if (read < 0)
  {
    GST_DEBUG_OBJECT(self, "socket connection closed");
    return ret;
  }
  const guint size = 16;
  g_autofree gchar *action = NULL;
  GInputStream *istream;
  action = g_malloc(size);
  GST_DEBUG_OBJECT(self, "waiting on socket for read...");
  istream = g_io_stream_get_input_stream(G_IO_STREAM(self->probe.s_con));
  if (istream)
  {
    read = g_input_stream_read(istream, action, size, NULL, NULL);
    if (read <= 0)
    {
      GST_DEBUG_OBJECT(self, "socket connection closed");
      return ret;
    }
    action[read] = '\0';
    GST_DEBUG_OBJECT(self, "Received action as %s", action);
    if (0 == g_strcmp0("pass", action))
    {
      GST_DEBUG_OBJECT(self, "Pass the buffer");
      ret = GST_PAD_PROBE_PASS;
    }
    else if (0 == g_strcmp0("drop", action))
    {
      GST_DEBUG_OBJECT(self, "Drop the buffer");
      ret = GST_PAD_PROBE_DROP;
    }
    return ret;
  }
  else
  {
    GST_DEBUG_OBJECT(self, "failed to get read stream");
  }
  GST_DEBUG_OBJECT(self, "handle_probe end");
  return ret;
}

static void
get_gst_buffer_as_json(GstdObject *object, GstBuffer *buffer, gchar **outstring)
{
  g_autofree gchar *pts = NULL;
  GST_DEBUG_OBJECT(object, "Preparing the buffer probe message");
  GstdIFormatter *formatter = g_object_new(GSTD_TYPE_JSON_BUILDER, NULL);
  // start buffer probe message json
  gstd_iformatter_begin_object(formatter);
  gstd_iformatter_set_member_name(formatter, "type");
  gstd_iformatter_set_string_value(formatter, "buffer");
  gstd_iformatter_set_member_name(formatter, "data");
  // start buffer data structure
  gstd_iformatter_begin_object(formatter);
  gstd_iformatter_set_member_name(formatter, "pts");
  pts = g_strdup_printf("%" GST_TIME_FORMAT, GST_TIME_ARGS(GST_BUFFER_PTS(buffer)));
  gstd_iformatter_set_string_value(formatter, pts);
  // end buffer data structure
  gstd_iformatter_end_object(formatter);
  // end buffer probe message json
  gstd_iformatter_end_object(formatter);
  gstd_iformatter_generate(formatter, outstring);
  g_object_unref(formatter);
}

static GstPadProbeReturn
buffer_probe_cb(GstPad *pad, GstPadProbeInfo *info, gpointer user_data)
{
  GstPadProbeReturn ret = GST_PAD_PROBE_OK;
  GstPadProbeType type = GST_PAD_PROBE_INFO_TYPE(info);
  if ((type & GST_PAD_PROBE_TYPE_BLOCK) || (type & GST_PAD_PROBE_TYPE_IDLE))
  {
    // filling the default return value
    ret = GST_PAD_PROBE_PASS;
  }
  GstBuffer *buffer;
  GstMemory *memory = NULL;
  g_autofree gchar *msgStr = NULL;
  GstdPad *self = GSTD_PAD(user_data);

  GST_DEBUG_OBJECT(self, "buffer probe callback function on %s pad of %s counter %u\n", GST_PAD_NAME(pad), GST_ELEMENT_NAME(GST_PAD_PARENT(pad)), self->probe.buf_counter);
  GST_DEBUG_OBJECT(pad, "buffer probe callback function on %s pad of %s counter %u\n", GST_PAD_NAME(pad), GST_ELEMENT_NAME(GST_PAD_PARENT(pad)), self->probe.buf_counter);
  self->probe.buf_counter++;
  buffer = GST_PAD_PROBE_INFO_BUFFER(info);
  get_gst_buffer_as_json(GSTD_OBJECT(self), buffer, &msgStr);
  if (buffer == NULL)
    return ret;
  memory = gst_buffer_peek_memory(buffer, 0);
  GST_DEBUG_OBJECT(self, "sending data: %s", msgStr);
  return handle_probe(self, type, msgStr, strlen(msgStr) + 1);
}

static GstPadProbeReturn
event_probe_cb(GstPad *pad, GstPadProbeInfo *info, gpointer user_data)
{
  GstPadProbeReturn ret = GST_PAD_PROBE_OK;
  GstPadProbeType type = GST_PAD_PROBE_INFO_TYPE(info);
  GstCaps *caps;
  char *str = NULL;
  GstEvent *event = GST_PAD_PROBE_INFO_EVENT(info);
  GstdPad *self = GSTD_PAD(user_data);
  if ((type & GST_PAD_PROBE_TYPE_BLOCK) || (type & GST_PAD_PROBE_TYPE_IDLE))
  {
    // filling the default return value
    ret = GST_PAD_PROBE_PASS;
  }
  GST_DEBUG_OBJECT(self, "event probe callback function on %s pad of %s", GST_PAD_NAME(pad), GST_ELEMENT_NAME(GST_PAD_PARENT(pad)));

  switch (GST_EVENT_TYPE(event))
  {
  case GST_EVENT_CAPS:
    gst_event_parse_caps(event, &caps);
    str = gst_caps_to_string(caps);
    GST_DEBUG_OBJECT(self, "probe event: %s", str);
    ret = handle_probe(
        self,
        GST_PAD_PROBE_INFO_TYPE(info),
        str,
        strlen(str) + 1);
    g_free(str);
    break;

  default:
    GST_DEBUG_OBJECT(self, "received event type: %s", GST_EVENT_TYPE_NAME(event));
    ret = handle_probe(
        self,
        GST_PAD_PROBE_INFO_TYPE(info),
        GST_EVENT_TYPE_NAME(event),
        strlen(GST_EVENT_TYPE_NAME(event)) + 1);
    break;
  }
  GST_DEBUG_OBJECT(self, "probe callback function end");
  return ret;
}

static GstdReturnCode
gstd_pad_update_default(GstdObject *object, const gchar *svalue)
{
  GstdReturnCode ret = GSTD_EOK;
  GParamSpec *pspec;
  GstdPad *self = GSTD_PAD(object);
  GstIterator *it;
  gboolean done = FALSE;
  GstPad *pad;
  GValue item = G_VALUE_INIT;
  gchar **tokens;

  GST_DEBUG_OBJECT(self, "pad update function %s", object->name);
  g_return_val_if_fail(svalue, GSTD_NULL_ARGUMENT);

  if (self->pspec)
  {
    pspec = self->pspec;
  }
  else
  {
    pspec = g_object_class_find_property(G_OBJECT_GET_CLASS(self->target),
                                         GSTD_OBJECT_NAME(self));
  }
  if (self->probe.installed)
  {
    return GSTD_EXISTING_RESOURCE;
  }
  self->probe.buf_counter = 0;

  GST_DEBUG_OBJECT(self, "pad update: svalue %s", svalue);
  tokens = g_strsplit(svalue, " ", 3);
  g_return_val_if_fail(tokens[0], GSTD_NULL_ARGUMENT); // pad probe type
  g_return_val_if_fail(tokens[1], GSTD_NULL_ARGUMENT); // socket path
  self->probe.type = g_strdup(tokens[0]);
  self->probe.socket_path = g_strdup(tokens[1]);
  GST_DEBUG_OBJECT(self, "pad update: probe type %s", self->probe.type);

  it = gst_element_iterate_src_pads(self->target);
  while (!done)
  {
    switch (gst_iterator_next(it, &item))
    {
    case GST_ITERATOR_OK:
      pad = g_value_get_object(&item);
      GST_DEBUG_OBJECT(self, "iterator: pad name %s", gst_pad_get_name(pad));
      if (!g_ascii_strcasecmp(gst_pad_get_name(pad), object->name))
      {
        if (!g_ascii_strcasecmp(self->probe.type, "event"))
        {
          self->probe.installed = TRUE;
          GST_DEBUG_OBJECT(self, "pad update: adding event probe");
          gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BLOCK | GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, event_probe_cb, self, NULL);
        }
        else if (!g_ascii_strcasecmp(self->probe.type, "buffer"))
        {
          self->probe.installed = TRUE;
          GST_DEBUG_OBJECT(self, "pad update: adding buffer probe");
          gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BLOCK | GST_PAD_PROBE_TYPE_BUFFER, buffer_probe_cb, self, NULL);
        }
        else
        {
          g_strfreev(tokens);
          return GSTD_NO_UPDATE;
        }
      }
      g_value_reset(&item);
      break;
    case GST_ITERATOR_RESYNC:
      gst_iterator_resync(it);
      break;
    case GST_ITERATOR_ERROR:
    case GST_ITERATOR_DONE:
      done = TRUE;
      break;
    }
  }
  g_strfreev(tokens);
  return ret;
}
