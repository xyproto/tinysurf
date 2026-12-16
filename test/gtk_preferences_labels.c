#include <string.h>

#include "utils/messages.h"
#include "gtk/compat.h"

const char *messages_get(const char *key)
{
	if (strcmp(key, "preferencesTitle") == 0)
		return "Preferences";
	if (strcmp(key, "preferencesStartup") == 0)
		return "<b>Startup</b>";
	if (strcmp(key, "preferencesTooltip") == 0)
		return "A tooltip";
	if (strcmp(key, "preferencesNetworkTabtitle") == 0)
		return "Network";
	if (strcmp(key, "preferencesProxy") == 0)
		return "<b>HTTP Proxy</b>";
	if (strcmp(key, "preferencesSecureDns") == 0)
		return "<b>Secure DNS</b>";
	if (strcmp(key, "preferencesPlaceholder") == 0)
		return "Server URL";
	if (strcmp(key, "preferencesSecureDnsQuad9") == 0)
		return "Quad9";
	return key;
}

static void callback(void)
{
}

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
int main(int argc, char **argv)
{
	const char *ui =
		"<interface>"
		"<object class='GtkWindow' id='window'>"
		"<property name='title'>preferencesTitle</property>"
		"<property name='child'><object class='GtkBox'>"
		"<child><object class='GtkLabel' id='label'>"
		"<property name='label'>preferencesStartup</property>"
		"<property name='use-markup'>1</property>"
		"<property name='tooltip-text'>preferencesTooltip</property>"
		"</object></child>"
		"<child><object class='GtkEntry' id='entry'>"
		"<property name='placeholder-text'>preferencesPlaceholder</property>"
		"</object></child>"
		"</object></property></object>"
		"<object class='GtkListStore' id='list'>"
		"<columns><column type='gchararray'/></columns><data>"
		"<row><col id='0'>preferencesSecureDnsQuad9</col></row>"
		"<row><col id='0'>Google</col></row>"
		"</data></object></interface>";
	GtkBuilder *builder;
	GtkTreeModel *model;
	GtkTreeIter iter;
	GError *error = NULL;
	char *value = NULL;
	char *source;
	GtkBuilderScope *scope;
	GRegex *regex;
	GMatchInfo *match;

	if (!gtk_init_check())
		return 77;

	builder = gtk_builder_new();
	g_assert_true(gtk_builder_add_from_string(builder, ui, -1, &error));
	g_assert_no_error(error);
	nsgtk_builder_translate_preferences(builder);
	g_assert_cmpstr(gtk_window_get_title(GTK_WINDOW(
				gtk_builder_get_object(builder, "window"))),
			==,
			"Preferences");
	g_assert_cmpstr(gtk_label_get_label(GTK_LABEL(
				gtk_builder_get_object(builder, "label"))),
			==,
			"<b>Startup</b>");
	g_assert_cmpstr(gtk_widget_get_tooltip_text(GTK_WIDGET(
				gtk_builder_get_object(builder, "label"))),
			==,
			"A tooltip");
	g_assert_cmpstr(gtk_entry_get_placeholder_text(GTK_ENTRY(
				gtk_builder_get_object(builder, "entry"))),
			==,
			"Server URL");
	model = GTK_TREE_MODEL(gtk_builder_get_object(builder, "list"));
	g_assert_true(gtk_tree_model_get_iter_first(model, &iter));
	gtk_tree_model_get(model, &iter, 0, &value, -1);
	g_assert_cmpstr(value, ==, "Quad9");
	g_free(value);
	g_assert_true(gtk_tree_model_iter_next(model, &iter));
	gtk_tree_model_get(model, &iter, 0, &value, -1);
	g_assert_cmpstr(value, ==, "Google");
	g_free(value);
	gtk_window_destroy(
		GTK_WINDOW(gtk_builder_get_object(builder, "window")));
	g_object_unref(builder);

	g_assert_cmpint(argc, ==, 2);
	g_assert_true(g_file_get_contents(argv[1], &source, NULL, &error));
	g_assert_no_error(error);
	scope = gtk_builder_cscope_new();
	regex = g_regex_new("handler=\"([^\"]+)\"", 0, 0, &error);
	g_assert_no_error(error);
	g_regex_match(regex, source, 0, &match);
	while (g_match_info_matches(match)) {
		char *name = g_match_info_fetch(match, 1);
		gtk_builder_cscope_add_callback_symbol(
			GTK_BUILDER_CSCOPE(scope), name, G_CALLBACK(callback));
		g_free(name);
		g_match_info_next(match, &error);
		g_assert_no_error(error);
	}
	g_match_info_free(match);
	g_regex_unref(regex);
	g_free(source);
	builder = gtk_builder_new();
	gtk_builder_set_scope(builder, scope);
	g_object_unref(scope);
	g_assert_true(gtk_builder_add_from_file(builder, argv[1], &error));
	g_assert_no_error(error);
	nsgtk_builder_translate_preferences(builder);
	g_assert_cmpstr(gtk_window_get_title(GTK_WINDOW(gtk_builder_get_object(
				builder, "dialogPreferences"))),
			==,
			"Preferences");
	g_assert_cmpstr(gtk_label_get_label(GTK_LABEL(
				gtk_builder_get_object(builder, "label36"))),
			==,
			"Network");
	g_assert_cmpstr(gtk_label_get_label(GTK_LABEL(
				gtk_builder_get_object(builder, "label37"))),
			==,
			"<b>HTTP Proxy</b>");
	g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(gtk_frame_get_label_widget(
				GTK_FRAME(gtk_builder_get_object(
					builder, "frame_secure_dns"))))),
			==,
			"Secure DNS");
	model = GTK_TREE_MODEL(
		gtk_builder_get_object(builder, "liststore_secure_dns"));
	g_assert_true(gtk_tree_model_get_iter_first(model, &iter));
	g_assert_true(gtk_tree_model_iter_next(model, &iter));
	gtk_tree_model_get(model, &iter, 0, &value, -1);
	g_assert_cmpstr(value, ==, "Quad9");
	g_free(value);
	gtk_window_destroy(GTK_WINDOW(
		gtk_builder_get_object(builder, "dialogPreferences")));
	g_object_unref(builder);
	return 0;
}
G_GNUC_END_IGNORE_DEPRECATIONS
