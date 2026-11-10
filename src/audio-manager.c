/*
 * Copyright (C) 2025-2026 Phosh.mobi e.V.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

#define G_LOG_DOMAIN "phosh-audio-manager"

#include "phosh-config.h"

#include "audio-manager.h"
#include "audio/audio-devices.h"

#include "gvc-mixer-control.h"

#include <glib/gi18n.h>

/**
 * PhoshAudioManager:
 *
 * Manage audio related properties
 */

enum {
  PROP_0,
  PROP_INPUT_ACTIVE,
  PROP_LAST_PROP
};
static GParamSpec *props[PROP_LAST_PROP];

struct _PhoshAudioManager {
  GObject            parent;

  GvcMixerControl   *mixer_control;

  PhoshAudioDevices *input_devices;
  PhoshAudioDevices *output_devices;

  gboolean input_active;
};

G_DEFINE_TYPE (PhoshAudioManager, phosh_audio_manager, G_TYPE_OBJECT)


static gboolean
is_ignored_input_app (GvcMixerStream *stream)
{
  const char *app_id = gvc_mixer_stream_get_application_id (stream);

  /* Volume controls keep an input stream open to show the input level */
  return g_strcmp0 (app_id, "org.gnome.VolumeControl") == 0 ||
         g_strcmp0 (app_id, "org.PulseAudio.pavucontrol") == 0;
}


static void
update_input_active (PhoshAudioManager *self)
{
  GvcMixerStream *source = gvc_mixer_control_get_default_source (self->mixer_control);
  g_autoptr (GSList) outputs = NULL;
  gboolean active = FALSE;

  if (source && gvc_mixer_stream_get_state (source) == GVC_STREAM_STATE_RUNNING) {
    outputs = gvc_mixer_control_get_source_outputs (self->mixer_control);

    for (GSList *l = outputs; l; l = l->next) {
      if (!is_ignored_input_app (l->data)) {
        active = TRUE;
        break;
      }
    }
  }

  if (self->input_active == active)
    return;

  self->input_active = active;
  g_debug ("Input active: %d", active);
  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_INPUT_ACTIVE]);
}


static void
on_input_streams_changed (PhoshAudioManager *self, guint id)
{
  update_input_active (self);
}


static void
phosh_audio_manager_get_property (GObject    *object,
                                  guint       property_id,
                                  GValue     *value,
                                  GParamSpec *pspec)
{
  PhoshAudioManager *self = PHOSH_AUDIO_MANAGER (object);

  switch (property_id) {
  case PROP_INPUT_ACTIVE:
    g_value_set_boolean (value, self->input_active);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}


static void
phosh_audio_manager_dispose (GObject *object)
{
  PhoshAudioManager *self = PHOSH_AUDIO_MANAGER (object);

  if (self->mixer_control)
    g_signal_handlers_disconnect_by_data (self->mixer_control, self);

  g_clear_object (&self->output_devices);
  g_clear_object (&self->input_devices);
  g_clear_object (&self->mixer_control);

  G_OBJECT_CLASS (phosh_audio_manager_parent_class)->dispose (object);
}


static void
phosh_audio_manager_class_init (PhoshAudioManagerClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->get_property = phosh_audio_manager_get_property;
  object_class->dispose = phosh_audio_manager_dispose;

  /**
   * PhoshAudioManager:input-active:
   *
   * Whether an application is currently recording from the default input
   */
  props[PROP_INPUT_ACTIVE] =
    g_param_spec_boolean ("input-active", "", "",
                          FALSE,
                          G_PARAM_READABLE | G_PARAM_STATIC_STRINGS | G_PARAM_EXPLICIT_NOTIFY);

  g_object_class_install_properties (object_class, PROP_LAST_PROP, props);
}


static void
phosh_audio_manager_init (PhoshAudioManager *self)
{
  self->mixer_control = gvc_mixer_control_new (_("Phone Shell Volume Control"));
  g_return_if_fail (self->mixer_control);

  g_object_connect (self->mixer_control,
                    "swapped-object-signal::stream-added", on_input_streams_changed, self,
                    "swapped-object-signal::stream-removed", on_input_streams_changed, self,
                    "swapped-object-signal::stream-changed", on_input_streams_changed, self,
                    "swapped-object-signal::default-source-changed", on_input_streams_changed, self,
                    NULL);
  gvc_mixer_control_open (self->mixer_control);

  self->output_devices = phosh_audio_devices_new (self->mixer_control, FALSE);
  self->input_devices = phosh_audio_devices_new (self->mixer_control, TRUE);
}


PhoshAudioManager *
phosh_audio_manager_get_default (void)
{
  static PhoshAudioManager *instance;

  if (instance == NULL) {
    instance = g_object_new (PHOSH_TYPE_AUDIO_MANAGER, NULL);
    g_object_add_weak_pointer (G_OBJECT (instance), (gpointer *) &instance);
  }

  return instance;
}


PhoshAudioDevices *
phosh_audio_manager_get_input_devices (PhoshAudioManager *self)
{
  g_return_val_if_fail (PHOSH_IS_AUDIO_MANAGER (self), NULL);

  return self->input_devices;
}


PhoshAudioDevices *
phosh_audio_manager_get_output_devices (PhoshAudioManager *self)
{
  g_return_val_if_fail (PHOSH_IS_AUDIO_MANAGER (self), NULL);

  return self->output_devices;
}


GvcMixerControl *
phosh_audio_manager_get_mixer_control (PhoshAudioManager *self)
{
  g_return_val_if_fail (PHOSH_IS_AUDIO_MANAGER (self), NULL);

  return self->mixer_control;
}


GvcMixerStream *
phosh_audio_manager_get_default_sink (PhoshAudioManager *self)
{
  g_return_val_if_fail (PHOSH_IS_AUDIO_MANAGER (self), NULL);

  return gvc_mixer_control_get_default_sink (self->mixer_control);
}

/**
 * phosh_audio_manager_get_default_source:
 * @self: The audio manager
 *
 * Gets the default input stream.
 *
 * Returns:(transfer none)(nullable): The default source
 */
GvcMixerStream *
phosh_audio_manager_get_default_source (PhoshAudioManager *self)
{
  g_return_val_if_fail (PHOSH_IS_AUDIO_MANAGER (self), NULL);

  return gvc_mixer_control_get_default_source (self->mixer_control);
}


/**
 * phosh_audio_manager_get_input_active:
 * @self: The audio manager
 *
 * Gets whether an application is currently recording from the default
 * input.
 *
 * Returns: %TRUE if there's an active input stream
 */
gboolean
phosh_audio_manager_get_input_active (PhoshAudioManager *self)
{
  g_return_val_if_fail (PHOSH_IS_AUDIO_MANAGER (self), FALSE);

  return self->input_active;
}


void
phosh_audio_manager_change_input (PhoshAudioManager *self, guint id)
{
  GvcMixerUIDevice *device;

  g_return_if_fail (PHOSH_IS_AUDIO_MANAGER (self));

  device = gvc_mixer_control_lookup_input_id (self->mixer_control, id);
  g_return_if_fail (device);

  gvc_mixer_control_change_input (self->mixer_control, device);
}


void
phosh_audio_manager_change_output (PhoshAudioManager *self, guint id)
{
  GvcMixerUIDevice *device;

  g_return_if_fail (PHOSH_IS_AUDIO_MANAGER (self));

  device = gvc_mixer_control_lookup_output_id (self->mixer_control, id);
  g_return_if_fail (device);

  gvc_mixer_control_change_output (self->mixer_control, device);
}
