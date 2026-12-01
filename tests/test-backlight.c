/*
 * Copyright © 2026 Phosh.mobi e.V.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "backlight.c"

#define PHOSH_TYPE_TEST_BACKLIGHT (phosh_test_backlight_get_type ())

G_DECLARE_FINAL_TYPE (PhoshTestBacklight, phosh_test_backlight, PHOSH, TEST_BACKLIGHT,
                      PhoshBacklight);

struct _PhoshTestBacklight {
  PhoshBacklight parent;

  GMainLoop     *loop;
};

G_DEFINE_TYPE (PhoshTestBacklight, phosh_test_backlight, PHOSH_TYPE_BACKLIGHT)


static int
phosh_test_backlight_set_level_finish (PhoshBacklight *backlight,
                                       GAsyncResult   *result,
                                       GError        **error)
{
  g_main_loop_quit (PHOSH_TEST_BACKLIGHT (backlight)->loop);

  return g_task_propagate_int (G_TASK (result), error);
}


static void
phosh_test_backlight_set_level (PhoshBacklight     *backlight,
                                int                 brightness,
                                GCancellable       *cancellable,
                                GAsyncReadyCallback callback,
                                gpointer            user_data)
{
  g_autoptr (GTask) task = g_task_new (backlight, cancellable, callback, user_data);

  g_task_return_int (task, brightness);
}


static void
phosh_test_backlight_class_init (PhoshTestBacklightClass *klass)
{
  PhoshBacklightClass *backlight_class = PHOSH_BACKLIGHT_CLASS (klass);

  backlight_class->set_level = phosh_test_backlight_set_level;
  backlight_class->set_level_finish = phosh_test_backlight_set_level_finish;
}


static void
phosh_test_backlight_init (PhoshTestBacklight *self)
{
}


static void
test_phosh_backlight_non_linear_scale (void)
{
  g_autoptr (GMainLoop) loop = g_main_loop_new (NULL, FALSE);
  PhoshTestBacklight *test_backlight = g_object_new (PHOSH_TYPE_TEST_BACKLIGHT, NULL);
  PhoshBacklight *backlight = PHOSH_BACKLIGHT (test_backlight);
  PhoshBacklightPrivate *priv = phosh_backlight_get_instance_private (backlight);

  test_backlight->loop = loop;
  phosh_backlight_set_range (backlight, 0, 100, PHOSH_BACKLIGHT_SCALE_NON_LINEAR);
  g_assert_cmpint (phosh_backlight_get_levels (backlight), ==, 101);

  phosh_backlight_set_relative (backlight, 1.0);
  g_main_loop_run (test_backlight->loop);
  g_assert_cmpint (priv->level.target, ==, 100);

  phosh_backlight_set_relative (backlight, 0.5);
  g_main_loop_run (test_backlight->loop);
  g_assert_cmpint (priv->level.target, ==, 50);


  phosh_backlight_set_relative (backlight, 0.0);
  g_main_loop_run (test_backlight->loop);
  g_assert_cmpint (priv->level.target, ==, 0);

  g_assert_finalize_object (backlight);
}


static void
test_phosh_backlight_linear_scale (void)
{
  g_autoptr (GMainLoop) loop = g_main_loop_new (NULL, FALSE);
  PhoshTestBacklight *test_backlight = g_object_new (PHOSH_TYPE_TEST_BACKLIGHT, NULL);
  PhoshBacklight *backlight = PHOSH_BACKLIGHT (test_backlight);
  PhoshBacklightPrivate *priv = phosh_backlight_get_instance_private (backlight);

  test_backlight->loop = loop;
  phosh_backlight_set_range (backlight, 0, 100, PHOSH_BACKLIGHT_SCALE_LINEAR);
  g_assert_cmpint (phosh_backlight_get_levels (backlight), ==, 101);

  phosh_backlight_set_relative (backlight, 1.0);
  g_main_loop_run (test_backlight->loop);
  g_assert_cmpint (priv->level.target, ==, 100);

  phosh_backlight_set_relative (backlight, 0.5);
  g_main_loop_run (test_backlight->loop);
  g_assert_cmpint (priv->level.target, ==, 9);

  phosh_backlight_set_relative (backlight, 0.0);
  g_main_loop_run (test_backlight->loop);
  g_assert_cmpint (priv->level.target, ==, 0);

  g_assert_finalize_object (backlight);
}


int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

  g_test_add_func ("/phosh/backlight/non-linear-scale", test_phosh_backlight_non_linear_scale);
  g_test_add_func ("/phosh/backlight/linear-scale", test_phosh_backlight_linear_scale);

  return g_test_run ();
}
