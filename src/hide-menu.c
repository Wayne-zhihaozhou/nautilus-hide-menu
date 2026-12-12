/*
 * hide-menu.c — Nautilus (GTK4) extension that removes three built-in
 * right-click items without touching the underlying actions' shortcuts:
 *
 *     Compress…        (action view.compress)
 *     Email…           (action view.send-email)   [邮件发送]
 *     Move to Trash    (action view.move-to-trash) [移动到回收站]
 *
 * How: nautilus builds the popup from a GMenuModel whose rows are gated with
 * hidden-when="action-disabled".  The actions live in the private
 * NautilusFilesView action group, inserted on the window widget as "view".
 *
 * GTK4 has no API to read a widget's action group, but it does support
 * per-action inheritance: a group inserted on a CHILD shadows only action
 * names it contains and lets every other action fall through to the parent.
 * So we insert a shadow "view" group holding exactly those three actions,
 * disabled, onto each popup menu (a child of the view).  Menu rows vanish,
 * while the Delete shortcut (which targets the view, not the popover) keeps
 * working because we never touch the view subtree's resolution.
 */

#include <glib-object.h>
#include <gio/gio.h>
#include <gtk/gtk.h>
#include <nautilus-extension.h>

typedef struct _HideMenuProvider      HideMenuProvider;
typedef struct _HideMenuProviderClass HideMenuProviderClass;

struct _HideMenuProvider      { GObject parent_instance; };
struct _HideMenuProviderClass { GObjectClass parent_class; };

static const gchar *TARGET_ACTIONS[] = {
    "move-to-trash", "send-email", "compress", NULL
};

/* Group of disabled actions that shadows only TARGET_ACTIONS. */
static GActionGroup *
make_shadow_group (void)
{
    GSimpleActionGroup *g = g_simple_action_group_new ();
    gint i;
    for (i = 0; TARGET_ACTIONS[i] != NULL; i++) {
        GSimpleAction *a = g_simple_action_new (TARGET_ACTIONS[i], NULL);
        g_simple_action_set_enabled (a, FALSE);
        g_action_map_add_action (G_ACTION_MAP (g), G_ACTION (a));
        g_object_unref (a);
    }
    return G_ACTION_GROUP (g);
}

/* Walk the widget tree and shadow the three actions on every visible popup. */
static void
patch_widget (GtkWidget *w)
{
    GtkWidget *child;

    if (GTK_IS_POPOVER (w) && gtk_widget_get_visible (w)) {
        GActionGroup *g = make_shadow_group ();
        gtk_widget_insert_action_group (w, "view", g);
        g_object_unref (g);
    }
    for (child = gtk_widget_get_first_child (w);
         child != NULL;
         child = gtk_widget_get_next_sibling (child))
        patch_widget (child);
}

static gboolean
patch_all_popovers (gpointer data)
{
    GApplication *app;
    GList *windows, *l;
    (void) data;

    app = g_application_get_default ();
    if (app != NULL && GTK_IS_APPLICATION (app)) {
        windows = gtk_application_get_windows (GTK_APPLICATION (app));
        for (l = windows; l != NULL; l = l->next)
            patch_widget (GTK_WIDGET (l->data));
    }
    return G_SOURCE_REMOVE;
}

static void
schedule_patch (void)
{
    g_idle_add (patch_all_popovers, NULL);
    g_timeout_add (40, patch_all_popovers, NULL);
}

/* --- NautilusMenuProvider ------------------------------------------------ */

static GList *
hide_menu_provider_get_file_items (NautilusMenuProvider *provider,
                                   GList                *files)
{
    (void) provider; (void) files;
    schedule_patch ();
    return NULL;   /* we add no items; we only remove built-ins */
}

static GList *
hide_menu_provider_get_background_items (NautilusMenuProvider *provider,
                                         NautilusFileInfo     *current_folder)
{
    (void) provider; (void) current_folder;
    schedule_patch ();
    return NULL;
}

static void
hide_menu_provider_iface_init (NautilusMenuProviderInterface *iface)
{
    iface->get_file_items       = hide_menu_provider_get_file_items;
    iface->get_background_items = hide_menu_provider_get_background_items;
}

static void hide_menu_provider_init       (HideMenuProvider *self)      { (void) self; }
static void hide_menu_provider_class_init (HideMenuProviderClass *klass){ (void) klass; }
static void hide_menu_provider_class_finalize (HideMenuProviderClass *klass){ (void) klass; }

G_DEFINE_DYNAMIC_TYPE_EXTENDED (HideMenuProvider, hide_menu_provider, G_TYPE_OBJECT, 0,
                                G_IMPLEMENT_INTERFACE_DYNAMIC (NAUTILUS_TYPE_MENU_PROVIDER,
                                                               hide_menu_provider_iface_init))

/* --- Module entry points ------------------------------------------------ */

void
nautilus_module_initialize (GTypeModule *module)
{
    hide_menu_provider_register_type (module);
}

void
nautilus_module_shutdown (void)
{
}

void
nautilus_module_list_types (const GType **types, int *num_types)
{
    static GType list[2] = { 0, 0 };
    list[0] = hide_menu_provider_get_type ();
    *types = list;
    *num_types = 1;
}
