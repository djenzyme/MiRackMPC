/*
 * osdialog for the MPC build: there is no desktop to pop dialogs on.
 *  - Messages are written to the log. Questions are answered "yes": they only follow the user's
 *    own menu choices (New, Revert), except crash recovery, which main.cpp handles first.
 *  - Save dialogs return a new, unused file name in the suggested folder ("Patch 001.vcv", ...);
 *    audio (.wav) always goes to the recordings folder (MIRACK_RECORDINGS) on the SD card.
 *  - Open dialogs are replaced by in-app file menus (src/mpc/mpc.cpp), so this returns NULL.
 */
#include "osdialog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int osdialog_message(osdialog_message_level level, osdialog_message_buttons buttons, const char *message) {
	static const char *names[] = {"info", "warning", "error"};
	fprintf(stderr, "[%s] %s\n", names[level >= 0 && level <= 2 ? level : 0], message);
	(void)buttons;
	return 1;
}

char *osdialog_file(osdialog_file_action action, const char *path, const char *filename, osdialog_filters *filters) {
	(void)filters;
	if (action != OSDIALOG_SAVE || !path)
		return NULL;

	char stem[256] = "";
	const char *ext = "vcv";
	if (filename) {
		snprintf(stem, sizeof(stem), "%s", filename);
		char *dot = strrchr(stem, '.');
		if (dot) {
			ext = filename + (dot - stem) + 1;
			*dot = 0;
		}
	}
	if (!stem[0] || strcmp(stem, "Untitled") == 0)
		snprintf(stem, sizeof(stem), "%s", strcmp(ext, "vcv") == 0 ? "Patch" : "Preset");

	/* Audio goes to the recordings folder on the SD card; anything else without a usable folder
	 * goes to the user folder. */
	struct stat dst;
	int isAudio = strcmp(ext, "wav") == 0 || strcmp(ext, "WAV") == 0;
	if (isAudio && getenv("MIRACK_RECORDINGS"))
		path = getenv("MIRACK_RECORDINGS");
	else if (!path[0] || stat(path, &dst) != 0 || !S_ISDIR(dst.st_mode))
		path = getenv("MIRACK_USER") ? getenv("MIRACK_USER") : ".";
	if (isAudio && (!stem[0] || strcmp(stem, "temp") == 0))
		snprintf(stem, sizeof(stem), "Sample");
	mkdir(path, 0755);
	char *out = malloc(4096);
	for (int i = 1; i < 10000; i++) {
		struct stat st;
		snprintf(out, 4096, "%s/%s %03d.%s", path, stem, i, ext);
		if (stat(out, &st) != 0)
			return out;
	}
	snprintf(out, 4096, "%s/%s.%s", path, stem, ext);
	return out;
}

/* osdialog_filters_parse/free come from dep/osdialog/osdialog.c. */

int osdialog_color_picker(osdialog_color *color, int opacity) {
	(void)color; (void)opacity;
	return 0;
}
