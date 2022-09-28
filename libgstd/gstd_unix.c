/*
 * GStreamer Daemon - Gst Launch under steroids
 * Copyright (c) 2015-2019 Ridgerun, LLC (http://www.ridgerun.com)
 * Copyright (c) 2023 Qualcomm Innovation Center, Inc. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <string.h>
#include <gio/gunixsocketaddress.h>

#include "gstd_unix.h"
GSocketConnection *async_connection;

/* Gstd TCP debugging category */
GST_DEBUG_CATEGORY_STATIC (gstd_unix_debug);
#define GST_CAT_DEFAULT gstd_unix_debug

#define GSTD_DEBUG_DEFAULT_LEVEL GST_LEVEL_INFO


struct _GstdUnix
{
  GstdSocket parent;
  gchar *unix_path;
  gchar *async_unix_path;
  guint num_ports;
  GSocketService *service;
  GSocketService *async_service;
};

struct _GstdUnixClass
{
  GstdSocketClass parent_class;
};

G_DEFINE_TYPE (GstdUnix, gstd_unix, GSTD_TYPE_SOCKET);

/* VTable */

static void gstd_unix_dispose (GObject *);
static GstdReturnCode gstd_unix_create_socket_service (GstdSocket * base,
    GSocketService ** service);
static gboolean gstd_unix_init_get_option_group (GstdIpc * base,
    GOptionGroup ** group);


static void
gstd_unix_class_init (GstdUnixClass * klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GstdIpcClass *gstdipc_class = GSTD_IPC_CLASS (klass);
  GstdSocketClass *socket_class = GSTD_SOCKET_CLASS (klass);
  guint debug_color;
  gstdipc_class->get_option_group =
      GST_DEBUG_FUNCPTR (gstd_unix_init_get_option_group);
  socket_class->create_socket_service =
      GST_DEBUG_FUNCPTR (gstd_unix_create_socket_service);
  object_class->dispose = gstd_unix_dispose;

  /* Initialize debug category with nice colors */
  debug_color = GST_DEBUG_FG_BLACK | GST_DEBUG_BOLD | GST_DEBUG_BG_WHITE;
  GST_DEBUG_CATEGORY_INIT (gstd_unix_debug, "gstdunix", debug_color,
      "Gstd UNIX category");
}

static void
gstd_unix_set_path (GstdUnix * self, const gchar * path)
{
  g_free (self->unix_path);

  if (path != NULL)
    self->unix_path = g_strdup (path);
  else
    self->unix_path = NULL;
}

static void
gstd_unix_set_async_path (GstdUnix * self, const gchar * path)
{
  g_free (self->async_unix_path);

  if (path != NULL)
    self->async_unix_path = g_strdup (path);
  else
    self->async_unix_path = NULL;
}

static void
gstd_unix_init (GstdUnix * self)
{
  gchar *default_path;
  GST_INFO_OBJECT (self, "Initializing gstd Unix");

  default_path =
      g_strdup_printf ("%s/%s", GSTD_RUN_STATE_DIR,
      GSTD_UNIX_DEFAULT_BASE_NAME);
  gstd_unix_set_path (self, default_path);
  gchar * default_async_path =
      g_strdup_printf ("%s/%s", GSTD_RUN_STATE_DIR,
      GSTD_UNIX_DEFAULT_ASYNC_BASE_NAME);
  gstd_unix_set_async_path (self, default_async_path);
  g_free (default_async_path);
  g_free (default_path);
  self->num_ports = GSTD_UNIX_DEFAULT_NUM_PORTS;

}

static void
gstd_unix_dispose (GObject * object)
{
  GstdUnix *self = GSTD_UNIX (object);
  GstdIpc *parent = GSTD_IPC (object);
  guint i;

  GST_INFO_OBJECT (object, "Deinitializing gstd UNIX");

  if (parent->enabled) {
    for (i = 0; i < self->num_ports; i++) {
      gchar *path_name = g_strdup_printf ("%s_%d", self->unix_path, i);

      if (unlink (path_name) != 0) {
        GST_ERROR_OBJECT (object, "Unable to delete UNIX path (%s)",
            strerror (errno));
      }
      g_free (path_name);
    }
  }

  if (NULL != self->unix_path) {
    g_free (self->unix_path);
    self->unix_path = NULL;
  }
  if (NULL != self->async_unix_path) {
    if (unlink (self->async_unix_path) != 0) {
      GST_ERROR_OBJECT (object, "Unable to delete UNIX path (%s)",
          strerror (errno));
    }
    g_free (self->async_unix_path);
    self->async_unix_path = NULL;
  }
  if (NULL != self->async_service) {
    GSocketListener *listener = G_SOCKET_LISTENER(self->async_service);
    GST_INFO_OBJECT(self, "Closing Async SOCKET connection for %s",
                      GSTD_OBJECT_NAME(self));
    g_socket_listener_close(listener);
  }

  G_OBJECT_CLASS (gstd_unix_parent_class)->dispose (object);
}

static gboolean
gstd_async_socket_callback(GSocketService *service,
                           GSocketConnection *connection, GObject *source_object, gpointer user_data)
{

  GInputStream *istream;
  gint read;
  const guint size = 1024 * 1024;
  gchar *message, *init_mesg;
  async_connection = connection;
  gchar **tokens;
  gchar *action;

  g_return_val_if_fail(service, FALSE);
  g_return_val_if_fail(connection, FALSE);
  g_return_val_if_fail(user_data, FALSE);
  g_print("Client connected to Async socket\n");

  istream = g_io_stream_get_input_stream(G_IO_STREAM(connection));
  GOutputStream *ostream = g_io_stream_get_output_stream(G_IO_STREAM(connection));
  init_mesg = g_strdup_printf("{\n  \"type\" : \"gstd-service-pid\",\n  \"source\" : \"gstd-service\",\n  \"pid\" : \"%d\"\n}", getpid());
  g_output_stream_write(ostream, init_mesg, strlen(init_mesg), NULL, NULL);
  g_free (init_mesg);

  message = g_malloc(size);

  while (TRUE)
  {
    read = g_input_stream_read(istream, message, size, NULL, NULL);

    /* Was connection closed? */
    if (read <= 0)
    {
      break;
    }
    message[read] = '\0';
    tokens = g_strsplit (message, " ", 2);
    action = tokens[0];
    if (!g_ascii_strcasecmp (action, "quit")) {
      g_strfreev (tokens);
      break;
    }
    g_strfreev (tokens);
  }

  g_free(message);

  return TRUE;
}

GstdReturnCode
gstd_unix_create_socket_service (GstdSocket * base, GSocketService ** service)
{
  GError *error = NULL;
  GstdUnix *self = GSTD_UNIX (base);
  gchar *path = self->unix_path;
  GSocketAddress *async_address;
  guint i;

  GST_DEBUG_OBJECT (self, "Getting UNIX Socket address");

  *service = g_threaded_socket_service_new (self->num_ports);

  for (i = 0; i < self->num_ports; i++) {
    GSocketAddress *address;
    gchar *path_name = g_strdup_printf ("%s_%d", path, i);

    address = g_unix_socket_address_new (path_name);
    g_free (path_name);

    g_socket_listener_add_address (G_SOCKET_LISTENER (*service),
        address,
        G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_DEFAULT, NULL, NULL, &error);
    if (error)
      goto noconnection;
  }

  self->async_service = g_threaded_socket_service_new(1);
  g_print ("Async socket service created\n");
  async_address = g_unix_socket_address_new(self->async_unix_path);
  g_print ("Async address created\n");
  g_socket_listener_add_address(G_SOCKET_LISTENER(self->async_service),
      async_address,
      G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_DEFAULT, NULL, NULL, &error);
  g_print ("Added async socket listner\n");
  if (error) {
    g_print ("%s\n", error->message);
    return GSTD_NO_CREATE;
  }
  g_signal_connect(self->async_service, "run", G_CALLBACK(gstd_async_socket_callback), self);
  return GSTD_EOK;

noconnection:
  {
    GST_ERROR_OBJECT (self, "%s", error->message);
    g_error_free (error);
    g_socket_service_stop (*service);
    *service = NULL;
    return GSTD_NO_CONNECTION;
  }
}

gboolean
gstd_unix_init_get_option_group (GstdIpc * base, GOptionGroup ** group)
{
  GstdUnix *self = GSTD_UNIX (base);
  GOptionEntry unix_args[] = {
    {"enable-unix-protocol", 'u', 0, G_OPTION_ARG_NONE, &base->enabled,
        "Enable attach the server through given UNIX socket ", NULL}
    ,
    {"unix-base-path", 'b', 0, G_OPTION_ARG_STRING, &self->unix_path,
          "Attach to the server using the given path (default /usr/local/var/run/gstd/gstd_default_unix_socket), "
          "a '_<port_number>' is appended to this path to create the ports, for instance if only one port is created, its path will be /usr/local/var/run/gstd/gstd_default_unix_socket_0",
        "unix-path"}
    ,
    {"unix-num-ports", 'c', 0, G_OPTION_ARG_INT, &self->num_ports,
          "Number of ports to use starting at base-port (default 1)",
        "unix-num-ports"}
    ,
    {"async-base-path", 0, 0, G_OPTION_ARG_STRING, &self->async_unix_path,
        "Attach to the asynchronous server using the given path (default " GSTD_RUN_STATE_DIR "/gstd/" GSTD_UNIX_DEFAULT_ASYNC_BASE_NAME ")",
        "async-unix-path"}
	,
    {NULL}
  };
  GST_DEBUG_OBJECT (self, "UNIX init group callback ");
  *group = g_option_group_new ("gstd-unix", ("UNIX Options"),
      ("Show UNIX Options"), NULL, NULL);

  g_option_group_add_entries (*group, unix_args);
  return TRUE;
}
