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
#include <cerrno>
#include <cstring>
#include <vector>

namespace rack {

std::string mpcUserDir(const std::string &sub) {
	std::string dir = assetLocal(sub);
	mkdir(dir.c_str(), 0755);
	return dir;
}

std::string mpcUniquePath(const std::string &dir, std::string stem, const std::string &ext) {
	// "Patch 001" -> "Patch", so that the next one is "Patch 002" and not "Patch 001 001"
	size_t digits = stem.find_last_not_of("0123456789");
	if (digits != std::string::npos && stem[digits] == ' ' && stem.size() - digits == 4)
		stem.erase(digits);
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

	// A window like the save box, not a small menu under the finger
	Menu *menu = gScene->createMenu();
	menu->box.size.x = 420;
	menu->addChild(construct<MenuLabel>(&MenuLabel::text, title));
	if (files.empty()) {
		menu->addChild(construct<MenuLabel>(&MenuLabel::text, "(nothing saved yet)"));
	}
	for (const FileEntry &f : files) {
		FilePickItem *item = new FilePickItem();
		item->text = f.name.substr(0, f.name.size() - ext.size() - 1);
		item->path = dir + "/" + f.name;
		item->onPick = onPick;
		menu->addChild(item);
	}
	MenuItem *cancel = new MenuItem();   // does nothing: a menu closes after a tap
	cancel->text = "Cancel";
	menu->addChild(cancel);
	// Centred. A list longer than the screen scrolls with two fingers.
	menu->box.pos.x = std::round((gScene->box.size.x - menu->box.size.x) / 2);
	menu->box.pos.y = std::max(0.f, std::min(60.f, gScene->box.size.y - menu->box.size.y));
}

namespace {

const float TOUCH_HEIGHT = 38;

struct ToastWidget : Widget {
	std::string text;
	double until = 0;
	void step() override {
		if (visible && glfwGetTime() > until)
			visible = false;
	}
	void draw(NVGcontext *vg) override {
		bndTooltipBackground(vg, 0, 0, box.size.x, box.size.y);
		bndIconLabelValue(vg, 0, (box.size.y - BND_WIDGET_HEIGHT) / 2, box.size.x, BND_WIDGET_HEIGHT, -1,
			bndGetTheme()->tooltipTheme.textColor, BND_CENTER, 15, text.c_str(), NULL);
	}
};

struct TouchButton : Button {
	std::function<void()> action;
	void draw(NVGcontext *vg) override {
		bndToolButton(vg, 0, 0, box.size.x, box.size.y, BND_CORNER_NONE, state, -1, NULL);
		bndIconLabelValue(vg, 0, (box.size.y - BND_WIDGET_HEIGHT) / 2, box.size.x, BND_WIDGET_HEIGHT, -1,
			bndGetTheme()->toolTheme.textColor, BND_CENTER, 15, text.c_str(), NULL);
	}
	void onAction(EventAction &e) override {
		action();   // may delete this
	}
};

struct NameField : TextField {
	std::function<void()> onEnter, onEscape, onChange;
	void draw(NVGcontext *vg) override {
		// a light selection colour: the name starts selected and has to be readable
		BNDtheme normal = *bndGetTheme(), light = normal;
		light.textFieldTheme.itemColor = nvgRGB(0x8c, 0xc4, 0xff);
		bndSetTheme(light);
		TextField::draw(vg);
		bndSetTheme(normal);
	}
	void onAction(EventAction &e) override {
		onEnter();
	}
	void onTextChange() override {
		if (onChange)
			onChange();
	}
	void onKey(EventKey &e) override {
		// these may delete this
		if (e.key == GLFW_KEY_ESCAPE || e.key == GLFW_KEY_ENTER || e.key == GLFW_KEY_KP_ENTER) {
			e.consumed = true;
			if (e.key == GLFW_KEY_ESCAPE) onEscape(); else onEnter();
			return;
		}
		TextField::onKey(e);
	}
};

struct SavePanel : OpaqueWidget {
	void draw(NVGcontext *vg) override {
		bndMenuBackground(vg, 0, 0, box.size.x, box.size.y, BND_CORNER_NONE);
		Widget::draw(vg);
	}
};

struct SaveOverlay : OpaqueWidget {
	std::string dir, ext;
	std::string replacing;   // the existing file that the next Save replaces
	std::function<bool(std::string)> onSave;
	SavePanel *panel;
	NameField *field;
	Label *note;
	TouchButton *saveButton;

	void setNote(const std::string &text, const std::string &button) {
		note->text = text;
		saveButton->text = button;
	}

	// The field keeps the keyboard, also after a button or the background was touched
	void step() override {
		if (!gFocusedWidget)
			gFocusedWidget = field;
		OpaqueWidget::step();
	}
	void onResize() override {
		panel->box.pos = Vec(std::round((box.size.x - panel->box.size.x) / 2), 60);
		OpaqueWidget::onResize();
	}
	void onHoverKey(EventHoverKey &e) override {
		e.consumed = true;
	}
	void onScroll(EventScroll &e) override {
		e.consumed = true;
	}

	void save() {
		std::string name = field->text;
		for (char &c : name) {
			if ((unsigned char)c < 32 || strchr("/\\:*?\"<>|", c))
				c = '-';   // not allowed on the card (exFAT)
		}
		std::string suffix = "." + ext;
		if (name.size() > suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
			name.erase(name.size() - suffix.size());
		name.erase(0, name.find_first_not_of(" ."));
		name.erase(name.find_last_not_of(" .") + 1);
		if (name.size() > 100)
			name.resize(100);
		if (name.empty()) {
			setNote("Please type a name.", "Save");
			return;
		}
		std::string path = dir + "/" + name + suffix;
		struct stat st;
		if (stat(path.c_str(), &st) == 0 && replacing != path) {
			setNote("\"" + name + "\" already exists. Replace it?", "Replace");
			replacing = path;
			return;
		}
		errno = 0;
		if (!onSave(path)) {
			setNote(std::string("Could not save: ") + (errno ? strerror(errno) : "unknown error"), "Save");
			return;
		}
		gScene->setOverlay(NULL);   // deletes this
		mpcToast("Saved as " + name);
	}
};

} // namespace

void mpcToast(const std::string &text) {
	static ToastWidget *toast = NULL;
	if (!gScene)
		return;
	if (!toast) {
		toast = new ToastWidget();
		gScene->addChild(toast);
	}
	toast->text = text;
	toast->box.size = Vec(bndLabelWidth(gVg, -1, text.c_str()) * 1.2f + 40, TOUCH_HEIGHT);
	toast->box.pos = Vec(std::round((gScene->box.size.x - toast->box.size.x) / 2), gScene->box.size.y - 70);
	toast->until = glfwGetTime() + 3.0;
	toast->visible = true;
	toast->dirty = true;
}

void mpcSaveDialog(const std::string &title, const std::string &dir, const std::string &stem, const std::string &ext, std::function<bool(std::string)> onSave) {
	const float width = 420, pad = 14;
	SaveOverlay *o = new SaveOverlay();
	o->dir = dir;
	o->ext = ext;
	o->onSave = onSave;

	o->panel = new SavePanel();
	o->panel->box.size = Vec(width, 170);
	o->addChild(o->panel);

	Label *heading = new Label();
	heading->text = title;
	heading->box.pos = Vec(pad - 5, 10);
	heading->box.size.x = width - 2 * pad;
	o->panel->addChild(heading);

	o->field = new NameField();
	o->field->box.pos = Vec(pad, 40);
	o->field->box.size.x = width - 2 * pad;
	std::string path = mpcUniquePath(dir, stem, ext);
	std::string name = stringFilename(path);
	o->field->setText(name.substr(0, name.size() - ext.size() - 1));
	o->field->selection = 0;   // all selected: typing replaces the name
	o->panel->addChild(o->field);

	o->note = new Label();
	o->note->box.pos = Vec(pad - 5, 72);
	o->note->box.size.x = width - 2 * pad;
	o->panel->addChild(o->note);

	TouchButton *cancel = new TouchButton();
	cancel->text = "Cancel";
	cancel->box.size = Vec(110, TOUCH_HEIGHT);
	cancel->box.pos = Vec(width - pad - 110 - 10 - 110, 170 - pad - TOUCH_HEIGHT);
	cancel->action = []() { gScene->setOverlay(NULL); };
	o->panel->addChild(cancel);

	o->saveButton = new TouchButton();
	o->saveButton->box.size = Vec(110, TOUCH_HEIGHT);
	o->saveButton->box.pos = Vec(width - pad - 110, 170 - pad - TOUCH_HEIGHT);
	o->saveButton->action = [o]() { o->save(); };
	o->panel->addChild(o->saveButton);

	const std::string hint = "Tap Save, or type another name on a USB keyboard.";
	o->setNote(hint, "Save");
	o->field->onEnter = [o]() { o->save(); };
	o->field->onEscape = []() { gScene->setOverlay(NULL); };
	o->field->onChange = [o, hint]() {
		o->replacing = "";
		o->setNote(hint, "Save");
	};

	gScene->setOverlay(o);
	gFocusedWidget = o->field;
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
