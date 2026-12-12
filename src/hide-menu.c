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

/* Marker stored on a popover once we have shadowed its actions. Lets the scan
 * skip already-patched popovers instead of re-inserting the same group on every
 * retry (GTK4 replaces same-name groups, but that still allocs a fresh
 * GSimpleActionGroup + three actions each time). */
#define PATCH_MARK "nautilus-hide-menu.patched"

/* Walk the widget tree and shadow the three actions on every visible popup.
 * Returns TRUE if at least one new popover got patched during this pass. */
static gboolean
patch_widget (GtkWidget *w)
{
    GtkWidget *child;
    gboolean patched = FALSE;

    if (GTK_IS_POPOVER (w) && gtk_widget_get_visible (w)) {
        if (g_object_get_data (G_OBJECT (w), PATCH_MARK) == NULL) {
            GActionGroup *g = make_shadow_group ();
            gtk_widget_insert_action_group (w, "view", g);
            g_object_unref (g);
            g_object_set_data (G_OBJECT (w), PATCH_MARK, GINT_TO_POINTER (1));
            patched = TRUE;
        }
    }
    for (child = gtk_widget_get_first_child (w);
         child != NULL;
         child = gtk_widget_get_next_sibling (child))
        patched |= patch_widget (child);
    return patched;
}

/* Scan interval while a menu request is pending, and how long we are willing to
 * keep scanning for it. get_file_items() runs before the popover is mapped, so
 * the menu simply does not exist on the first tick; we need a few short retries,
 * but a *bounded* number of them. */
#define SCAN_INTERVAL_MS 16
#define SCAN_MAX_US      (3 * G_TIME_SPAN_SECOND)

static guint  scan_source_id = 0;
static gint64 scan_deadline  = 0;

/* One tick of the bounded scan. Stops as soon as something was patched (the
 * group stays on the popover afterwards, so there is nothing left to do) or as
 * soon as the deadline passes. */
static gboolean
scan_tick (gpointer data)
{
    GApplication *app;
    GList *windows, *l;
    gboolean patched = FALSE;
    (void) data;

    app = g_application_get_default ();
    windows = GTK_IS_APPLICATION (app)
              ? gtk_application_get_windows (GTK_APPLICATION (app))
              : NULL;
    for (l = windows; l != NULL; l = l->next)
        patched |= patch_widget (GTK_WIDGET (l->data));

    /* Stop when something was patched (the group stays on the popover, so
     * there is nothing left to do), when there is nothing to scan (e.g. a
     * --gapplication-service instance woken only for D-Bus traffic), or when
     * the deadline passed. Always terminal: never poll forever. */
    if (patched || windows == NULL || g_get_monotonic_time () >= scan_deadline) {
        scan_source_id = 0;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void
schedule_patch (void)
{
    /* Bounded, request-scoped scan. A permanent g_idle_add() poller here would
     * keep the main loop permanently busy (idle sources are always ready, so
     * the callback runs back-to-back) and pin a core at 100% for as long as the
     * process lives — including short-lived --gapplication-service instances
     * that never exit while the source exists. */
    scan_deadline = g_get_monotonic_time () + SCAN_MAX_US;

    if (scan_source_id != 0)
        return;   /* a scan is already running; it now runs until the new deadline */

    scan_source_id = g_timeout_add (SCAN_INTERVAL_MS, scan_tick, NULL);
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
    /* Never leave a source behind in a process that may outlive this module. */
    if (scan_source_id != 0) {
        g_source_remove (scan_source_id);
        scan_source_id = 0;
    }
}

void
nautilus_module_list_types (const GType **types, int *num_types)
{
    static GType list[2] = { 0, 0 };
    list[0] = hide_menu_provider_get_type ();
    *types = list;
    *num_types = 1;
}
