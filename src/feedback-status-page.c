/*
 * Copyright (C) 2025 The Phosh Developers
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Author: Guido Günther <agx@sigxcpu.org>
 */

#define G_LOG_DOMAIN "phosh-phosh-feedback-status-page"

#include "phosh-config.h"

#include "feedback-status-page.h"
#include "feedback-manager.h"
#include "notifications/notify-manager.h"
#include "shell-priv.h"

/**
 * Phosh_feedback_status_page:
 *
 * The status page for the feedback settings
 */

struct _PhoshFeedbackStatusPage {
  PhoshStatusPage       parent;
  PhoshFeedbackManager *manager;
  GtkSwitch *dnd_switch;
  GtkImage *icon;
};
G_DEFINE_TYPE (PhoshFeedbackStatusPage, phosh_feedback_status_page, PHOSH_TYPE_STATUS_PAGE)

static gboolean
dnd_to_icon_name (GBinding     *binding,
                  const GValue *from_value,
                  GValue       *to_value,
                  gpointer      user_data)
{
  gboolean do_not_disturb = g_value_get_boolean (from_value);
  const char *icon_name;

  icon_name = do_not_disturb ? "chat-none-symbolic" : "chat-symbolic";
  g_value_set_string (to_value, icon_name);
  return TRUE;
}

static void
on_dnd_row_activated (PhoshFeedbackStatusPage *self)
{
  gboolean dnd;
  g_assert (PHOSH_IS_FEEDBACK_STATUS_PAGE (self));

  dnd = phosh_feedback_manager_get_do_not_disturb (self->manager);
  gtk_switch_set_active (self->dnd_switch, !dnd);
}

static void
on_dnd_switch_activated (PhoshFeedbackStatusPage *self)
{
  g_assert (PHOSH_IS_FEEDBACK_STATUS_PAGE (self));
  g_signal_emit_by_name (self, "done", NULL);
}

static void
phosh_feedback_status_page_finalize (GObject *object)
{
  PhoshFeedbackStatusPage *self = PHOSH_FEEDBACK_STATUS_PAGE (object);

  g_clear_object (&self->manager);
  G_OBJECT_CLASS (phosh_feedback_status_page_parent_class)->finalize (object);
}


static void
phosh_feedback_status_page_class_init (PhoshFeedbackStatusPageClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->finalize = phosh_feedback_status_page_finalize;

  gtk_widget_class_set_template_from_resource (widget_class,
                                               "/mobi/phosh/ui/feedback-status-page.ui");

  gtk_widget_class_bind_template_child (widget_class, PhoshFeedbackStatusPage, dnd_switch);
  gtk_widget_class_bind_template_child (widget_class, PhoshFeedbackStatusPage, icon);

  gtk_widget_class_bind_template_callback (widget_class, on_dnd_row_activated);
  gtk_widget_class_bind_template_callback (widget_class, on_dnd_switch_activated);
}


static void
phosh_feedback_status_page_init (PhoshFeedbackStatusPage *self)
{
  g_autoptr (GSettings) settings = NULL;

  gtk_widget_init_template (GTK_WIDGET (self));

  g_set_object (&self->manager, phosh_shell_get_feedback_manager (phosh_shell_get_default ()));

  g_object_bind_property (self->manager, "do-not-disturb",
                          self->dnd_switch, "active",
                          G_BINDING_BIDIRECTIONAL | G_BINDING_SYNC_CREATE);

  g_object_bind_property_full (self->manager, "do-not-disturb",
                               self->icon, "icon-name",
                               G_BINDING_SYNC_CREATE,
                               dnd_to_icon_name,
                               NULL, NULL, NULL);

  settings = g_settings_new (PHOSH_NOTIFICATIONS_SCHEMA_ID);
  g_settings_bind (settings, PHOSH_NOTIFICATIONS_KEY_SHOW_BANNERS,
                   self->manager, "do-not-disturb",
                   G_SETTINGS_BIND_DEFAULT | G_SETTINGS_BIND_INVERT_BOOLEAN);
}


PhoshFeedbackStatusPage *
phosh_feedback_status_page_new (void)
{
  return g_object_new (PHOSH_TYPE_FEEDBACK_STATUS_PAGE, NULL);
}
