/*
 * Copyright (C) 2020 Purism SPC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxpcpu.org>
 */

#define G_LOG_DOMAIN "phosh-feedback-manager"

#include "phosh-config.h"

#include "feedback-manager.h"
#include "notifications/notify-manager.h"
#include "shell-priv.h"
#include "util.h"

#include <libfeedback.h>

/**
 * PhoshFeedbackManager:
 *
 * Sends and configures user feedback
 */

#define PHOSH_FEEDBACK_ICON_FULL "notification-full-symbolic"

enum {
  PROP_0,
  PROP_ICON_NAME,
  PROP_PROFILE,
  PROP_PRESENT,
  PROP_DO_NOT_DISTURB,
  PROP_LAST_PROP
};
static GParamSpec *props[PROP_LAST_PROP];

struct _PhoshFeedbackManager {
  GObject     parent;

  const char *profile;
  char       *icon_name;
  gboolean    inited;
  gboolean    do_not_disturb;
  char       *prev_profile;
  gboolean    has_message;

  /* signal emission hooks */
  gulong      button_clicked_hook_id;
  gulong      row_activated_hook_id;
  gulong      long_press_hook_id;
};

G_DEFINE_TYPE (PhoshFeedbackManager, phosh_feedback_manager, G_TYPE_OBJECT);


static void
on_event_triggered (LfbEvent      *event,
                    GAsyncResult  *res,
                    LfbEvent     **cmp)
{
  g_autoptr (GError) err = NULL;

  if (!lfb_event_trigger_feedback_finish (event, res, &err)) {
    if (g_error_matches (err, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)) {
      g_debug ("Feedbackd service not found: %s", err->message);
    } else {
      g_warning ("Failed to trigger feedback for '%s': %s",
                 lfb_event_get_event (event), err->message);
    }
  }
}


static void
phosh_feedback_manager_update (PhoshFeedbackManager *self)
{
  g_autofree char *icon_name = g_strdup (self->icon_name);
  const char *profile = self->profile;

  if (self->inited)
    self->profile = lfb_get_feedback_profile ();
  g_free (self->icon_name);
  self->icon_name = g_strdup_printf ("notification-%s%s%s-symbolic",
                                     self->profile,
                                     self->do_not_disturb ? "-dnd" : "",
                                     self->has_message ? "-message" : "");

  g_debug ("Feedback profile set to: '%s', icon '%s'", self->profile,  self->icon_name);

  if (profile != self->profile)
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_PROFILE]);
  if (g_strcmp0 (icon_name, self->icon_name) != 0)
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_ICON_NAME]);
}


gboolean
phosh_feedback_manager_get_do_not_disturb (PhoshFeedbackManager *self)
{
  g_return_val_if_fail (PHOSH_IS_FEEDBACK_MANAGER (self), FALSE);
  return self->do_not_disturb;
}


void
phosh_feedback_manager_set_do_not_disturb (PhoshFeedbackManager *self, gboolean do_not_disturb)
{
  g_return_if_fail (PHOSH_IS_FEEDBACK_MANAGER (self));
  if (self->do_not_disturb == do_not_disturb)
    return;

  g_debug ("Do not disturb: %d", do_not_disturb);
  self->do_not_disturb = do_not_disturb;
  phosh_feedback_manager_update (self);

  if (self->do_not_disturb) {
    g_set_str (&self->prev_profile, phosh_feedback_manager_get_profile (self));
    phosh_feedback_manager_set_profile (self, "silent");
  } else {
    /* Restore previous profile only if user didn't change it in between */
    if (g_str_equal (phosh_feedback_manager_get_profile (self), "silent") &&
        self->prev_profile)
      phosh_feedback_manager_set_profile (self, self->prev_profile);
  }

  g_object_notify_by_pspec (G_OBJECT (self), props[PROP_DO_NOT_DISTURB]);
}


static void
phosh_feedback_manager_get_property (GObject    *object,
                                     guint       property_id,
                                     GValue     *value,
                                     GParamSpec *pspec)
{
  PhoshFeedbackManager *self = PHOSH_FEEDBACK_MANAGER (object);

  switch (property_id) {
  case PROP_ICON_NAME:
    g_value_set_string (value, self->icon_name);
    break;
  case PROP_PROFILE:
    g_value_set_string (value, self->profile);
    break;
  case PROP_PRESENT:
    g_value_set_boolean (value, self->inited);
    break;
  case PROP_DO_NOT_DISTURB:
    g_value_set_boolean (value, self->do_not_disturb);
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}


static void
phosh_feedback_manager_set_property (GObject      *object,
                                     guint         property_id,
                                     const GValue *value,
                                     GParamSpec   *pspec)
{
  PhoshFeedbackManager *self = PHOSH_FEEDBACK_MANAGER (object);

  switch (property_id) {
  case PROP_DO_NOT_DISTURB:
    phosh_feedback_manager_set_do_not_disturb (self, g_value_get_boolean (value));
    break;
  default:
    G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
    break;
  }
}

static void
on_notification_count_changed (PhoshFeedbackManager *self,
                               guint                 position,
                               guint                 removed,
                               guint                 added,
                               GListModel           *list)
{
  g_return_if_fail (PHOSH_IS_FEEDBACK_MANAGER (self));
  g_return_if_fail (G_IS_LIST_MODEL (list));
  self->has_message = !!g_list_model_get_n_items (list);
  phosh_feedback_manager_update (self);
}


static void
on_profile_changed (PhoshFeedbackManager *self, GParamSpec *psepc, LfbGdbusFeedback *proxy)
{
  g_return_if_fail (PHOSH_IS_FEEDBACK_MANAGER (self));

  phosh_feedback_manager_update (self);
}


static gboolean
on_signal_hook (GSignalInvocationHint *ihint,
                guint                  n_param_values,
                const GValue          *param_values,
                gpointer               user_data)
{
  const char *event_name = user_data;

  g_return_val_if_fail (event_name, TRUE);

  phosh_trigger_feedback (event_name, FALSE);
  return TRUE;
}


static void
phosh_feedback_manager_constructed (GObject *object)
{
  PhoshFeedbackManager *self = PHOSH_FEEDBACK_MANAGER (object);
  g_autoptr(GError) error = NULL;

  G_OBJECT_CLASS (phosh_feedback_manager_parent_class)->constructed (object);

  if (lfb_init (PHOSH_APP_ID, &error)) {
    g_debug ("Libfeedback inited");
    self->inited = TRUE;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_PROFILE]);
  } else {
    g_warning ("Failed to init libfeedback: %s", error->message);
    return;
  }

  g_signal_connect_swapped (lfb_get_proxy (),
                            "notify::profile",
                            (GCallback)on_profile_changed,
                            self);
  phosh_feedback_manager_update (self);
}


static gulong
connect_hook (const char *signal_name, GType type, const char *event_name)
{
  g_autoptr (GTypeClass) type_class = NULL;
  guint signal_id;
  gulong hook_id;

  type_class = g_type_class_ref (type);
  signal_id = g_signal_lookup (signal_name, type);
  hook_id = g_signal_add_emission_hook (signal_id, 0, on_signal_hook, (gpointer)event_name, NULL);

  return hook_id;
}


static void
clear_hook (gulong *hook_id, const char *signal_name, GType type)
{
  g_autoptr (GTypeClass) type_class = NULL;
  guint signal_id;

  if (!*hook_id)
    return;

  type_class = g_type_class_ref (type);
  signal_id = g_signal_lookup (signal_name, type);
  g_signal_remove_emission_hook (signal_id, *hook_id);

  *hook_id = 0;
}


static void
phosh_feedback_manager_finalize (GObject *object)
{
  PhoshFeedbackManager *self = PHOSH_FEEDBACK_MANAGER (object);

  if (self->inited) {
    g_signal_handlers_disconnect_by_data (lfb_get_proxy (), self);
    lfb_uninit ();
    self->inited = FALSE;
  }

  g_clear_pointer (&self->icon_name, g_free);
  g_clear_pointer (&self->prev_profile, g_free);
  clear_hook (&self->button_clicked_hook_id, "clicked", GTK_TYPE_BUTTON);
  clear_hook (&self->row_activated_hook_id, "row-activated", GTK_TYPE_LIST_BOX);
  clear_hook (&self->long_press_hook_id, "pressed", GTK_TYPE_GESTURE_LONG_PRESS);

  G_OBJECT_CLASS (phosh_feedback_manager_parent_class)->finalize (object);
}


static void
phosh_feedback_manager_class_init (PhoshFeedbackManagerClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->constructed = phosh_feedback_manager_constructed;
  object_class->finalize = phosh_feedback_manager_finalize;

  object_class->get_property = phosh_feedback_manager_get_property;
  object_class->set_property = phosh_feedback_manager_set_property;

  /**
   * PhoshFeedbackManager:icon-name:
   *
   * The feedback icon name
   */
  props[PROP_ICON_NAME] =
    g_param_spec_string ("icon-name", "", "",
                         PHOSH_FEEDBACK_ICON_FULL,
                         G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY);
  /**
   * PhoshFeedbackManager:profile:
   *
   * The feedback profile name
   */
  props[PROP_PROFILE] =
    g_param_spec_string ("profile", "", "",
                         "",
                         G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY);
  /**
   * PhoshFeedbackManager:present:
   *
   * Whether feedback manager is present
   */
  props[PROP_PRESENT] =
    g_param_spec_boolean ("present", "", "",
                          FALSE,
                          G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY);
  /**
   * PhoshFeedbackManager:do-not-disturb:
   *
   * Whether DND is active
   */
  props[PROP_DO_NOT_DISTURB] =
    g_param_spec_boolean ("do-not-disturb", "", "",
                          FALSE,
                          G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS | G_PARAM_EXPLICIT_NOTIFY);

  g_object_class_install_properties (object_class, PROP_LAST_PROP, props);
}


static void
phosh_feedback_manager_init (PhoshFeedbackManager *self)
{
  self->profile = "full";
  g_set_str (&self->icon_name, PHOSH_FEEDBACK_ICON_FULL);
}


PhoshFeedbackManager *
phosh_feedback_manager_new (void)
{
  return g_object_new (PHOSH_TYPE_FEEDBACK_MANAGER, NULL);
}


const char *
phosh_feedback_manager_get_icon_name (PhoshFeedbackManager *self)
{
  g_return_val_if_fail (PHOSH_IS_FEEDBACK_MANAGER (self), NULL);

  return self->icon_name;
}


const char *
phosh_feedback_manager_get_profile (PhoshFeedbackManager *self)
{
  g_return_val_if_fail (PHOSH_IS_FEEDBACK_MANAGER (self), NULL);

  return self->profile;
}


void
phosh_feedback_manager_set_profile (PhoshFeedbackManager *self, const char *profile)
{
  g_return_if_fail (PHOSH_IS_FEEDBACK_MANAGER (self));

  g_debug ("Setting feedback profile to %s", profile);
  lfb_set_feedback_profile (profile);
}


void
phosh_feedback_manager_toggle (PhoshFeedbackManager *self)
{
  const char *profile = "silent", *old;

  g_return_if_fail (PHOSH_IS_FEEDBACK_MANAGER (self));
  g_return_if_fail (self->inited);

  old = lfb_get_feedback_profile ();
  if (!g_strcmp0 (old, "silent"))
    profile = "full";
  else if (!g_strcmp0 (old, "full"))
    profile = "quiet";

  phosh_feedback_manager_set_profile (self, profile);
}


/**
 * phosh_trigger_feedback:
 * @name: The event's name to trigger feedback for
 *
 * Trigger feedback for the given event asynchronously
 */
void
phosh_trigger_feedback (const char *name, gboolean important)
{
  g_autoptr (LfbEvent) event = NULL;

  g_return_if_fail (lfb_is_initted ());
  g_return_if_fail (name);

  event = lfb_event_new (name);
  if (important)
    lfb_event_set_important (event, TRUE);

  lfb_event_trigger_feedback_async (event,
                                    NULL,
                                    (GAsyncReadyCallback)on_event_triggered,
                                    NULL);
}

/**
 * phosh_feedback_manager_setup_late:
 * @self: The feedback manager
 *
 * Setup hooks and handlers to be run late during startup.
 */
void
phosh_feedback_manager_setup_late (PhoshFeedbackManager *self)
{
  GListModel *model;
  g_return_if_fail (PHOSH_IS_FEEDBACK_MANAGER (self));

  /* Setup signal emission hooks that trigger event feedback. */
  self->button_clicked_hook_id = connect_hook ("clicked", GTK_TYPE_BUTTON, "button-pressed");
  self->row_activated_hook_id = connect_hook ("row-activated", GTK_TYPE_LIST_BOX, "button-pressed");
  self->long_press_hook_id = connect_hook ("pressed",
                                           GTK_TYPE_GESTURE_LONG_PRESS,
                                           "button-pressed");

  /* We connect signal here as notify manager is not ready when feedback manager is constructed */
  model = G_LIST_MODEL (phosh_notify_manager_get_list (phosh_notify_manager_get_default ()));
  g_signal_connect_object (model,
                           "items-changed",
                           G_CALLBACK (on_notification_count_changed),
                           self,
                           G_CONNECT_SWAPPED);
  on_notification_count_changed (self, 0, 0, 0, model);
}
