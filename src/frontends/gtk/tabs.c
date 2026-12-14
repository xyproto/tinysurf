/*
 * Copyright 2008 Michael Lester <element3260@gmail.com>
 *
 * This file is part of TinySurf, https://github.com/xyproto/tinysurf
 *
 * TinySurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * TinySurf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <stdint.h>
#include <string.h>

#include "utils/nsoption.h"
#include "utils/log.h"
#include "utils/nsurl.h"
#include "tinysurf/browser_window.h"
#include "desktop/search.h"

#include "gtk/compat.h"
#include "gtk/toolbar_items.h"
#include "gtk/scaffolding.h"
#include "gtk/window.h"
#include "gtk/search.h"
#include "gtk/tabs.h"

#define TAB_WIDTH_N_CHARS 22

#define CLOSED_TAB_MAX 25

static struct nsurl *closed_tabs[CLOSED_TAB_MAX];
static int closed_tab_count;

/**
 * Remove a page from the notebook it is in.
 */
static void nsgtk_tab_close_page(GtkWidget *page)
{
	GtkNotebook *notebook;

	notebook = GTK_NOTEBOOK(
		gtk_widget_get_ancestor(page, GTK_TYPE_NOTEBOOK));
	if (notebook != NULL) {
		gtk_notebook_remove_page(notebook,
					 gtk_notebook_page_num(notebook, page));
	}
}


/**
 * gtk handler for clicking the close button of a tab
 */
static void nsgtk_tab_close_clicked(GtkButton *button, gpointer user_data)
{
	nsgtk_tab_close_page(GTK_WIDGET(user_data));
}


/**
 * gtk event handler for button release on tab hbox
 */
static void nsgtk_tab_button_release(GtkGestureClick *gesture,
				     gint n_press,
				     gdouble x,
				     gdouble y,
				     gpointer user_data)
{
	nsgtk_tab_close_page(GTK_WIDGET(user_data));
}


/**
 * Create a notebook tab label
 *
 * \param page The page content widget
 * \param title The title of the page
 * \param icon_pixbuf The icon of the page
 */
static GtkWidget *nsgtk_tab_label_setup(GtkWidget *page,
					const char *title,
					GdkPixbuf *icon_pixbuf)
{
	GtkWidget *hbox, *favicon, *label, *button;
	GtkGesture *gesture;

	/* horizontal box */
	hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3);

	/* construct a favicon */
	favicon = gtk_image_new();
	if (icon_pixbuf != NULL) {
		nsgtk_image_set_from_pixbuf(GTK_IMAGE(favicon), icon_pixbuf);
	}

	/* construct a label */
	label = gtk_label_new(title);
	gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
	gtk_label_set_single_line_mode(GTK_LABEL(label), TRUE);
	gtk_label_set_width_chars(GTK_LABEL(label), TAB_WIDTH_N_CHARS);
	gtk_label_set_max_width_chars(GTK_LABEL(label), TAB_WIDTH_N_CHARS);
	gtk_label_set_xalign(GTK_LABEL(label), 0.0);
	nsgtk_widget_set_alignment(label, GTK_ALIGN_START, GTK_ALIGN_CENTER);
	nsgtk_widget_set_margins(label, 0, 0);

	/* construct a close button  */
	button = gtk_button_new();
	gtk_button_set_child(GTK_BUTTON(button),
			     nsgtk_image_new_from_icon_name(NSGTK_STOCK_CLOSE));
	gtk_widget_set_focus_on_click(button, FALSE);
	gtk_button_set_has_frame(GTK_BUTTON(button), FALSE);
	gtk_widget_set_tooltip_text(button, "Close this tab.");

	/* pack the widgets into the label box */
	gtk_box_append(GTK_BOX(hbox), favicon);
	gtk_box_append(GTK_BOX(hbox), label);
	gtk_box_append(GTK_BOX(hbox), button);

	/* make the icon and label widgets findable by name */
	g_object_set_data(G_OBJECT(hbox), "favicon", favicon);
	g_object_set_data(G_OBJECT(hbox), "label", label);

	/* attach signal handlers */
	g_signal_connect(
		button, "clicked", G_CALLBACK(nsgtk_tab_close_clicked), page);

	/* middle click closes the tab */
	gesture = gtk_gesture_click_new();
	gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture), 2);
	g_signal_connect(gesture,
			 "released",
			 G_CALLBACK(nsgtk_tab_button_release),
			 page);
	gtk_widget_add_controller(hbox, GTK_EVENT_CONTROLLER(gesture));

	return hbox;
}


/**
 * The switch-page gtk signal handler
 *
 * \param notebook The notebook being changed
 * \param selpage The notebook page selected
 * \param selpagenum The currently selected page number
 * \param user_data Unused
 */
static void nsgtk_tab_switch_page_after(GtkNotebook *notebook,
					GtkWidget *selpage,
					guint selpagenum,
					gpointer user_data)
{
	GtkWidget *addtab;
	GtkWidget *menubar;
	struct gui_window *gw;

	addtab = g_object_get_data(G_OBJECT(notebook), "addtab");
	menubar = nsgtk_scaffolding_menu_bar(
		nsgtk_scaffolding_from_notebook(notebook));
	gw = g_object_get_data(G_OBJECT(selpage), "gui_window");
	if (gw != NULL) {
		/* tab with web page in it */
		nsgtk_scaffolding_set_top_level(gw);
		gtk_widget_set_visible(addtab, TRUE);
		gtk_widget_set_sensitive(GTK_WIDGET(menubar), true);
	} else {
		/* tab with non browser content (e.g. tb customize) */
		gtk_widget_set_visible(addtab, FALSE);
		gtk_widget_set_sensitive(GTK_WIDGET(menubar), false);
	}
}

/**
 * The tab orientation signal handler
 *
 * \param notebook The notebook being changed
 * \param page_num The currently selected page number
 * \param user_data Unused
 */
static void nsgtk_tab_orientation(GtkNotebook *notebook)
{
	switch (nsoption_int(position_tab)) {
	case 0:
		gtk_notebook_set_tab_pos(notebook, GTK_POS_TOP);
		break;

	case 1:
		gtk_notebook_set_tab_pos(notebook, GTK_POS_LEFT);
		break;

	case 2:
		gtk_notebook_set_tab_pos(notebook, GTK_POS_RIGHT);
		break;

	case 3:
		gtk_notebook_set_tab_pos(notebook, GTK_POS_BOTTOM);
		break;
	}
}

/**
 * gtk handler for clicking the new tab button
 */
static void nsgtk_tab_newtab_clicked(GtkButton *button, gpointer user_data)
{
	GtkNotebook *notebook = GTK_NOTEBOOK(user_data);
	GtkWidget *page;
	struct gui_window *gw;

	page = gtk_notebook_get_nth_page(
		notebook, gtk_notebook_get_current_page(notebook));
	if (page == NULL) {
		return;
	}
	gw = g_object_get_data(G_OBJECT(page), "gui_window");
	if (gw != NULL &&
	    nsgtk_window_item_activate(gw, NEWTAB_BUTTON) != NSERROR_OK) {
		NSLOG(tinysurf, INFO, "Failed to open new tab.");
	}
}


/**
 * adds a "new tab" button next to the tabs
 */
static void nsgtk_tab_add_newtab(GtkNotebook *notebook)
{
	GtkWidget *add;

	add = gtk_button_new();
	gtk_button_set_child(GTK_BUTTON(add),
			     nsgtk_image_new_from_icon_name(NSGTK_STOCK_ADD));
	gtk_button_set_has_frame(GTK_BUTTON(add), FALSE);
	gtk_widget_set_focus_on_click(add, FALSE);
	gtk_widget_set_tooltip_text(add, "New Tab");
	g_signal_connect(
		add, "clicked", G_CALLBACK(nsgtk_tab_newtab_clicked), notebook);

	gtk_notebook_set_action_widget(notebook, add, GTK_PACK_END);

	g_object_set_data(G_OBJECT(notebook), "addtab", add);
}


/**
 * callback to alter tab visibility when pages are added or removed
 */
static void
nsgtk_tab_visibility_update(GtkNotebook *notebook, GtkWidget *child, guint page)
{
	gint pagec = gtk_notebook_get_n_pages(notebook);

	gtk_notebook_set_show_tabs(notebook,
				   nsoption_bool(show_single_tab) || pagec > 1);
}


/* exported interface documented in gtk/tabs.h */
void nsgtk_tab_options_changed(GtkNotebook *notebook)
{
	nsgtk_tab_orientation(notebook);
	nsgtk_tab_visibility_update(notebook, NULL, 0);
}


/* exported interface documented in gtk/tabs.h */
nserror nsgtk_notebook_create(GtkBuilder *builder, GtkNotebook **notebook_out)
{
	GtkNotebook *notebook;

	notebook = GTK_NOTEBOOK(gtk_builder_get_object(builder, "notebook"));

	nsgtk_tab_add_newtab(notebook);

	g_signal_connect_after(notebook,
			       "switch-page",
			       G_CALLBACK(nsgtk_tab_switch_page_after),
			       NULL);
	g_signal_connect(notebook,
			 "page-removed",
			 G_CALLBACK(nsgtk_tab_visibility_update),
			 NULL);
	g_signal_connect(notebook,
			 "page-added",
			 G_CALLBACK(nsgtk_tab_visibility_update),
			 NULL);

	nsgtk_tab_options_changed(notebook);

	*notebook_out = notebook;

	return NSERROR_OK;
}

/* exported interface documented in gtk/tabs.h */
nserror nsgtk_tab_add_page(GtkNotebook *notebook,
			   GtkWidget *tab_contents,
			   bool background,
			   const char *title,
			   GdkPixbuf *icon_pixbuf)
{
	GtkWidget *tabBox;
	gint remember;
	gint newpage;

	tabBox = nsgtk_tab_label_setup(tab_contents, title, icon_pixbuf);

	remember = gtk_notebook_get_current_page(notebook);

	newpage = gtk_notebook_append_page(notebook, tab_contents, tabBox);

	gtk_notebook_set_tab_reorderable(notebook, tab_contents, true);

	gtk_widget_set_visible(tab_contents, TRUE);

	if (background) {
		gtk_notebook_set_current_page(notebook, remember);
	} else {
		gtk_notebook_set_current_page(notebook, newpage);
	}

	return NSERROR_OK;
}


/* exported interface documented in gtk/tabs.h */
void nsgtk_tab_add(struct gui_window *gw,
		   GtkWidget *tab_contents,
		   bool background,
		   const char *title,
		   GdkPixbuf *icon_pixbuf)
{
	GtkNotebook *notebook;

	g_object_set_data(G_OBJECT(tab_contents), "gui_window", gw);

	notebook = nsgtk_scaffolding_notebook(nsgtk_get_scaffold(gw));

	nsgtk_tab_add_page(
		notebook, tab_contents, background, title, icon_pixbuf);
}


/* exported interface documented in gtk/tabs.h */
nserror nsgtk_tab_set_icon(GtkWidget *page, GdkPixbuf *pixbuf)
{
	GtkImage *favicon;
	GtkWidget *tab_label;
	GtkNotebook *notebook;

	if (pixbuf == NULL) {
		return NSERROR_INVALID;
	}
	notebook = GTK_NOTEBOOK(
		gtk_widget_get_ancestor(page, GTK_TYPE_NOTEBOOK));
	if (notebook == NULL) {
		return NSERROR_BAD_PARAMETER;
	}

	tab_label = gtk_notebook_get_tab_label(notebook, page);
	if (tab_label == NULL) {
		return NSERROR_INVALID;
	}

	favicon = GTK_IMAGE(g_object_get_data(G_OBJECT(tab_label), "favicon"));

	nsgtk_image_set_from_pixbuf(favicon, pixbuf);

	return NSERROR_OK;
}


/* exported interface documented in gtk/tabs.h */
nserror nsgtk_tab_set_title(GtkWidget *page, const char *title)
{
	GtkLabel *label;
	GtkWidget *tab_label;
	GtkNotebook *notebook;

	if (title == NULL) {
		return NSERROR_INVALID;
	}

	notebook = GTK_NOTEBOOK(
		gtk_widget_get_ancestor(page, GTK_TYPE_NOTEBOOK));
	if (notebook == NULL) {
		return NSERROR_BAD_PARAMETER;
	}

	tab_label = gtk_notebook_get_tab_label(notebook, page);
	if (tab_label == NULL) {
		return NSERROR_INVALID;
	}

	label = GTK_LABEL(g_object_get_data(G_OBJECT(tab_label), "label"));

	gtk_label_set_text(label, title);
	gtk_widget_set_tooltip_text(tab_label, title);

	return NSERROR_OK;
}

/* exported interface documented in gtk/tabs.h */
nserror nsgtk_tab_close_current(GtkNotebook *notebook)
{
	gint pagen;
	GtkWidget *page;
	struct gui_window *gw;

	pagen = gtk_notebook_get_current_page(notebook);
	if (pagen == -1) {
		return NSERROR_OK;
	}

	page = gtk_notebook_get_nth_page(notebook, pagen);
	if (page == NULL) {
		return NSERROR_OK;
	}

	gw = g_object_get_data(G_OBJECT(page), "gui_window");
	if (gw == NULL) {
		return NSERROR_OK;
	}

	nsgtk_window_destroy_browser(gw);

	return NSERROR_OK;
}

nserror nsgtk_tab_prev(GtkNotebook *notebook)
{
	gtk_notebook_prev_page(notebook);

	return NSERROR_OK;
}

nserror nsgtk_tab_next(GtkNotebook *notebook)
{
	gtk_notebook_next_page(notebook);

	return NSERROR_OK;
}

nserror nsgtk_tab_select(GtkNotebook *notebook, int index)
{
	int pages = gtk_notebook_get_n_pages(notebook);

	if (pages <= 0) {
		return NSERROR_OK;
	}
	if (index < 0 || index >= pages) {
		index = pages - 1;
	}
	gtk_notebook_set_current_page(notebook, index);

	return NSERROR_OK;
}

void nsgtk_tab_remember_closed(struct nsurl *url)
{
	if (url == NULL) {
		return;
	}
	if (closed_tab_count == CLOSED_TAB_MAX) {
		nsurl_unref(closed_tabs[0]);
		memmove(closed_tabs,
			closed_tabs + 1,
			sizeof(closed_tabs[0]) * (CLOSED_TAB_MAX - 1));
		closed_tab_count--;
	}
	closed_tabs[closed_tab_count++] = nsurl_ref(url);
}

struct nsurl *nsgtk_tab_take_closed(void)
{
	if (closed_tab_count == 0) {
		return NULL;
	}
	return closed_tabs[--closed_tab_count];
}

void nsgtk_tab_forget_closed(void)
{
	while (closed_tab_count > 0) {
		nsurl_unref(closed_tabs[--closed_tab_count]);
	}
}
