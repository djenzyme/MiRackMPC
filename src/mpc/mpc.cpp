// MPC-specific UI helpers: touch-friendly file picking, unique file names, pinch zoom.
#ifdef MPC
#include "mpc/mpc.hpp"
#include "app.hpp"
#include "window.hpp"
#include "asset.hpp"
#include <GLFW/glfw3.h>
#include "mpc/glfw_mpc.h"
#include <dirent.h>
#include <sys/stat.h>
#include <algorithm>
#include <vector>

namespace rack {

std::string mpcUserDir(const std::string &sub) {
	std::string dir = assetLocal(sub);
	mkdir(dir.c_str(), 0755);
	return dir;
}

std::string mpcUniquePath(const std::string &dir, std::string stem, const std::string &ext) {
	if (stem.empty() || stem == "Untitled")
		stem = (ext == "vcv") ? "Patch" : "Preset";
	mkdir(dir.c_str(), 0755);
	for (int i = 1; i < 10000; i++) {
		std::string path = stringf("%s/%s %03d.%s", dir.c_str(), stem.c_str(), i, ext.c_str());
		struct stat st;
		if (stat(path.c_str(), &st) != 0)
			return path;
	}
	return stringf("%s/%s.%s", dir.c_str(), stem.c_str(), ext.c_str());
}

namespace {

struct FilePickItem : MenuItem {
	std::string path;
	std::function<void(std::string)> onPick;
	void onAction(EventAction &e) override {
		onPick(path);
	}
};

struct FileEntry {
	std::string name;
	time_t mtime;
};

} // namespace

void mpcFileMenu(const std::string &title, const std::string &dir, const std::string &ext, std::function<void(std::string)> onPick) {
	std::vector<FileEntry> files;
	if (DIR *d = opendir(dir.c_str())) {
		while (struct dirent *ent = readdir(d)) {
			std::string name = ent->d_name;
			if (name.empty() || name[0] == '.')
				continue;
			if (stringExtension(name) != ext)
				continue;
			struct stat st;
			if (stat((dir + "/" + name).c_str(), &st) != 0 || !S_ISREG(st.st_mode))
				continue;
			files.push_back({name, st.st_mtime});
		}
		closedir(d);
	}
	// newest first
	std::sort(files.begin(), files.end(), [](const FileEntry &a, const FileEntry &b) {
		return a.mtime != b.mtime ? a.mtime > b.mtime : a.name < b.name;
	});

	Menu *menu = gScene->createMenu();
	menu->addChild(construct<MenuLabel>(&MenuLabel::text, title));
	if (files.empty()) {
		menu->addChild(construct<MenuLabel>(&MenuLabel::text, "(no ." + ext + " files in " + dir + ")"));
	}
	for (const FileEntry &f : files) {
		FilePickItem *item = new FilePickItem();
		item->text = f.name.substr(0, f.name.size() - ext.size() - 1);
		item->path = dir + "/" + f.name;
		item->onPick = onPick;
		menu->addChild(item);
	}
	gScene->adjustMenuPosition(menu);
}

// Pinch zoom: keep the point between the fingers where it is.
static void magnifyCallback(GLFWwindow *window, double scale, double x, double y) {
	if (!gRackScene || !gRackScene->zoomWidget || !gRackScene->scrollWidget)
		return;
	ZoomWidget *zw = gRackScene->zoomWidget;
	ScrollWidget *sw = gRackScene->scrollWidget;
	float oldZoom = zw->zoom;
	float newZoom = clamp((float)(oldZoom * scale), 0.25f, 2.0f);
	if (newZoom == oldZoom)
		return;
	// finger point in the scroll widget's coordinates
	Vec p = Vec(x, y).div(gPixelRatio).minus(sw->getAbsoluteOffset(Vec(0, 0)));
	zw->setZoom(newZoom);
	sw->offset = sw->offset.plus(p).mult(newZoom / oldZoom).minus(p);
	sw->updateForOffsetChange();
	if (gToolbar && gToolbar->zoomSlider)
		gToolbar->zoomSlider->setValue(newZoom * 100.0);
}

void mpcWindowInit() {
	glfwMpcSetMagnifyCallback(gWindow, magnifyCallback);
}

} // namespace rack
#endif // MPC
