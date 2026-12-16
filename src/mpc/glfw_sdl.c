/*
 * glfw_sdl.c - the subset of the GLFW 3.3 API that miRack uses, implemented on SDL2.
 *
 * Written for running miRack on the Akai MPC Live III (and similar boards) without X: SDL2's
 * KMSDRM video driver draws straight to the display and its evdev code reads the touch screen,
 * mouse and keyboard.
 *
 * On top of plain SDL it adds:
 *  - Rotation. The app always sees a landscape window. When MIRACK_ROTATION is 90, 180 or 270 it
 *    draws into an offscreen framebuffer that glfwSwapBuffers copies, turned, onto the panel.
 *    Touch and mouse positions are turned the opposite way.
 *  - Touch gestures. One finger acts as the left mouse button. Two fingers pan (sent as scroll
 *    events) and pinch (sent to glfwMpcSetMagnifyCallback).
 *
 * Environment variables:
 *  MIRACK_ROTATION        0, 90, 180 or 270 (default 0). 270: landscape pixel (X, Y) is shown at
 *                         panel pixel (Y, panelHeight - 1 - X), which is what the MPC Live III needs.
 *  MIRACK_TOUCH_ROTATION  rotation applied to touch input (default: same as MIRACK_ROTATION)
 *  MIRACK_SCALE           UI scale reported as the window content scale (default 1)
 *  MIRACK_TAP_MS          how long a finger must stay down, still, before it counts as a press
 *                         rather than the start of a two-finger gesture (default 70)
 */

#include <SDL.h>
#include <GLES2/gl2.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "mpc/glfw_mpc.h"

/* ------------------------------------------------------------------------------------------ */
/* State                                                                                       */

struct GLFWwindow {
	SDL_Window *sdl;
	SDL_GLContext gl;
	int shouldClose;
	int panelW, panelH;     /* physical display, as scanned out */
	int w, h;               /* what the app sees (landscape when rotated) */
	int inputModes[8];

	GLFWkeyfun keyCb;
	GLFWcharfun charCb;
	GLFWmousebuttonfun buttonCb;
	GLFWcursorposfun cursorPosCb;
	GLFWcursorenterfun cursorEnterCb;
	GLFWscrollfun scrollCb;
	GLFWdropfun dropCb;
	GLFWwindowsizefun sizeCb;
	GLFWmagnifyfun_mpc magnifyCb;

	double cursorX, cursorY;
	char keys[GLFW_KEY_LAST + 1];
	char buttons[GLFW_MOUSE_BUTTON_LAST + 1];
	int mods;

	/* offscreen target for rotation */
	GLuint fbo, fboTex, fboStencil;
	GLuint blitProg, blitVbo;
	GLint blitPosLoc, blitUvLoc, blitTexLoc;
};

static struct {
	int initialized;
	GLFWerrorfun errorCb;
	int rotation, touchRotation;
	float scale;
	Uint32 tapMs;
	Uint64 timerOffset;
	char *clipboard;
	GLFWwindow *window;
	GLFWvidmode mode;
	int hints[16];
} G;

/* one dummy monitor */
static int dummyMonitor;

/* touch tracking */
#define MAX_FINGERS 10
static struct {
	SDL_FingerID id[MAX_FINGERS];
	double x[MAX_FINGERS], y[MAX_FINGERS];   /* in window coordinates */
	int count;
	/* primary finger, before it becomes a press */
	int pending;            /* finger down, press not sent yet */
	Uint32 downTime;
	double downX, downY;
	int pressed;            /* left button currently held because of a finger */
	int gesture;            /* two or more fingers: no clicks until all are lifted */
	double lastCx, lastCy, lastDist;
	double startDist;       /* finger spread when the gesture began */
	int zooming;            /* pinch recognised: spread changed by more than 8% */
	int moved;              /* a finger moved since the gesture was last processed */
} T;

static void reportError(int code, const char *msg) {
	if (G.errorCb)
		G.errorCb(code, msg);
	else
		fprintf(stderr, "glfw-sdl error %d: %s\n", code, msg);
}

/* ------------------------------------------------------------------------------------------ */
/* Rotation helpers (continuous coordinates, top-left origin)                                  */

/* Map a point on the panel (px, py) to the app's window coordinates. */
static void panelToWindow(int rotation, const GLFWwindow *win, double px, double py, double *x, double *y) {
	double W = win->panelW, H = win->panelH;
	switch (rotation) {
		case 90:  *x = py;      *y = W - px; break;
		case 180: *x = W - px;  *y = H - py; break;
		case 270: *x = H - py;  *y = px;     break;
		default:  *x = px;      *y = py;     break;
	}
}

/* ------------------------------------------------------------------------------------------ */
/* Offscreen framebuffer and rotated blit                                                      */

static GLuint compileShader(GLenum type, const char *src) {
	GLuint s = glCreateShader(type);
	glShaderSource(s, 1, &src, NULL);
	glCompileShader(s);
	GLint ok = 0;
	glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char log[512];
		glGetShaderInfoLog(s, sizeof(log), NULL, log);
		reportError(GLFW_PLATFORM_ERROR, log);
	}
	return s;
}

static int setupRotation(GLFWwindow *win) {
	glGenTextures(1, &win->fboTex);
	glBindTexture(GL_TEXTURE_2D, win->fboTex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, win->w, win->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glBindTexture(GL_TEXTURE_2D, 0);

	/* NanoVG needs a stencil buffer for concave fills. */
	glGenRenderbuffers(1, &win->fboStencil);
	glBindRenderbuffer(GL_RENDERBUFFER, win->fboStencil);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, win->w, win->h);
	glBindRenderbuffer(GL_RENDERBUFFER, 0);

	glGenFramebuffers(1, &win->fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, win->fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, win->fboTex, 0);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, win->fboStencil);
	GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	if (status != GL_FRAMEBUFFER_COMPLETE) {
		char msg[96];
		snprintf(msg, sizeof(msg), "offscreen framebuffer incomplete (0x%x)", status);
		reportError(GLFW_PLATFORM_ERROR, msg);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		return 0;
	}

	const char *vs =
		"attribute vec2 aPos;\n"
		"attribute vec2 aUv;\n"
		"varying vec2 vUv;\n"
		"void main() { vUv = aUv; gl_Position = vec4(aPos, 0.0, 1.0); }\n";
	const char *fs =
		"precision mediump float;\n"
		"varying vec2 vUv;\n"
		"uniform sampler2D uTex;\n"
		"void main() { gl_FragColor = vec4(texture2D(uTex, vUv).rgb, 1.0); }\n";
	win->blitProg = glCreateProgram();
	glAttachShader(win->blitProg, compileShader(GL_VERTEX_SHADER, vs));
	glAttachShader(win->blitProg, compileShader(GL_FRAGMENT_SHADER, fs));
	glLinkProgram(win->blitProg);
	win->blitPosLoc = glGetAttribLocation(win->blitProg, "aPos");
	win->blitUvLoc = glGetAttribLocation(win->blitProg, "aUv");
	win->blitTexLoc = glGetUniformLocation(win->blitProg, "uTex");

	/* Quad over the whole panel. For each corner, find which point of the app's image belongs
	 * there and turn it into a texture coordinate (texture v = 1 is the top of the image). */
	const double cornerPx[4][2] = {{0, 0}, {win->panelW, 0}, {0, win->panelH}, {win->panelW, win->panelH}};
	const float cornerNdc[4][2] = {{-1, 1}, {1, 1}, {-1, -1}, {1, -1}};
	float verts[16];
	for (int i = 0; i < 4; i++) {
		double X, Y;
		panelToWindow(G.rotation, win, cornerPx[i][0], cornerPx[i][1], &X, &Y);
		verts[i * 4 + 0] = cornerNdc[i][0];
		verts[i * 4 + 1] = cornerNdc[i][1];
		verts[i * 4 + 2] = (float)(X / win->w);
		verts[i * 4 + 3] = (float)(1.0 - Y / win->h);
	}
	glGenBuffers(1, &win->blitVbo);
	glBindBuffer(GL_ARRAY_BUFFER, win->blitVbo);
	glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	glBindFramebuffer(GL_FRAMEBUFFER, win->fbo);
	return 1;
}

static void blitRotated(GLFWwindow *win) {
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, win->panelW, win->panelH);
	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

	glUseProgram(win->blitProg);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, win->fboTex);
	glUniform1i(win->blitTexLoc, 0);
	glBindBuffer(GL_ARRAY_BUFFER, win->blitVbo);
	glEnableVertexAttribArray(win->blitPosLoc);
	glEnableVertexAttribArray(win->blitUvLoc);
	glVertexAttribPointer(win->blitPosLoc, 2, GL_FLOAT, GL_FALSE, 16, (void *)0);
	glVertexAttribPointer(win->blitUvLoc, 2, GL_FLOAT, GL_FALSE, 16, (void *)8);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glDisableVertexAttribArray(win->blitPosLoc);
	glDisableVertexAttribArray(win->blitUvLoc);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindTexture(GL_TEXTURE_2D, 0);
	glUseProgram(0);

	SDL_GL_SwapWindow(win->sdl);

	/* back to the offscreen target for the next frame */
	glBindFramebuffer(GL_FRAMEBUFFER, win->fbo);
	glViewport(0, 0, win->w, win->h);
}

/* ------------------------------------------------------------------------------------------ */
/* Keyboard                                                                                    */

static int translateKey(SDL_Scancode sc) {
	if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z)
		return GLFW_KEY_A + (sc - SDL_SCANCODE_A);
	if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9)
		return GLFW_KEY_1 + (sc - SDL_SCANCODE_1);
	if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12)
		return GLFW_KEY_F1 + (sc - SDL_SCANCODE_F1);
	if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9)
		return GLFW_KEY_KP_1 + (sc - SDL_SCANCODE_KP_1);
	switch (sc) {
		case SDL_SCANCODE_0: return GLFW_KEY_0;
		case SDL_SCANCODE_RETURN: return GLFW_KEY_ENTER;
		case SDL_SCANCODE_ESCAPE: return GLFW_KEY_ESCAPE;
		case SDL_SCANCODE_BACKSPACE: return GLFW_KEY_BACKSPACE;
		case SDL_SCANCODE_TAB: return GLFW_KEY_TAB;
		case SDL_SCANCODE_SPACE: return GLFW_KEY_SPACE;
		case SDL_SCANCODE_MINUS: return GLFW_KEY_MINUS;
		case SDL_SCANCODE_EQUALS: return GLFW_KEY_EQUAL;
		case SDL_SCANCODE_LEFTBRACKET: return GLFW_KEY_LEFT_BRACKET;
		case SDL_SCANCODE_RIGHTBRACKET: return GLFW_KEY_RIGHT_BRACKET;
		case SDL_SCANCODE_BACKSLASH: return GLFW_KEY_BACKSLASH;
		case SDL_SCANCODE_SEMICOLON: return GLFW_KEY_SEMICOLON;
		case SDL_SCANCODE_APOSTROPHE: return GLFW_KEY_APOSTROPHE;
		case SDL_SCANCODE_GRAVE: return GLFW_KEY_GRAVE_ACCENT;
		case SDL_SCANCODE_COMMA: return GLFW_KEY_COMMA;
		case SDL_SCANCODE_PERIOD: return GLFW_KEY_PERIOD;
		case SDL_SCANCODE_SLASH: return GLFW_KEY_SLASH;
		case SDL_SCANCODE_NONUSBACKSLASH: return GLFW_KEY_WORLD_1;
		case SDL_SCANCODE_CAPSLOCK: return GLFW_KEY_CAPS_LOCK;
		case SDL_SCANCODE_PRINTSCREEN: return GLFW_KEY_PRINT_SCREEN;
		case SDL_SCANCODE_SCROLLLOCK: return GLFW_KEY_SCROLL_LOCK;
		case SDL_SCANCODE_PAUSE: return GLFW_KEY_PAUSE;
		case SDL_SCANCODE_INSERT: return GLFW_KEY_INSERT;
		case SDL_SCANCODE_HOME: return GLFW_KEY_HOME;
		case SDL_SCANCODE_PAGEUP: return GLFW_KEY_PAGE_UP;
		case SDL_SCANCODE_DELETE: return GLFW_KEY_DELETE;
		case SDL_SCANCODE_END: return GLFW_KEY_END;
		case SDL_SCANCODE_PAGEDOWN: return GLFW_KEY_PAGE_DOWN;
		case SDL_SCANCODE_RIGHT: return GLFW_KEY_RIGHT;
		case SDL_SCANCODE_LEFT: return GLFW_KEY_LEFT;
		case SDL_SCANCODE_DOWN: return GLFW_KEY_DOWN;
		case SDL_SCANCODE_UP: return GLFW_KEY_UP;
		case SDL_SCANCODE_NUMLOCKCLEAR: return GLFW_KEY_NUM_LOCK;
		case SDL_SCANCODE_KP_DIVIDE: return GLFW_KEY_KP_DIVIDE;
		case SDL_SCANCODE_KP_MULTIPLY: return GLFW_KEY_KP_MULTIPLY;
		case SDL_SCANCODE_KP_MINUS: return GLFW_KEY_KP_SUBTRACT;
		case SDL_SCANCODE_KP_PLUS: return GLFW_KEY_KP_ADD;
		case SDL_SCANCODE_KP_ENTER: return GLFW_KEY_KP_ENTER;
		case SDL_SCANCODE_KP_0: return GLFW_KEY_KP_0;
		case SDL_SCANCODE_KP_PERIOD: return GLFW_KEY_KP_DECIMAL;
		case SDL_SCANCODE_KP_EQUALS: return GLFW_KEY_KP_EQUAL;
		case SDL_SCANCODE_MENU: return GLFW_KEY_MENU;
		case SDL_SCANCODE_LCTRL: return GLFW_KEY_LEFT_CONTROL;
		case SDL_SCANCODE_LSHIFT: return GLFW_KEY_LEFT_SHIFT;
		case SDL_SCANCODE_LALT: return GLFW_KEY_LEFT_ALT;
		case SDL_SCANCODE_LGUI: return GLFW_KEY_LEFT_SUPER;
		case SDL_SCANCODE_RCTRL: return GLFW_KEY_RIGHT_CONTROL;
		case SDL_SCANCODE_RSHIFT: return GLFW_KEY_RIGHT_SHIFT;
		case SDL_SCANCODE_RALT: return GLFW_KEY_RIGHT_ALT;
		case SDL_SCANCODE_RGUI: return GLFW_KEY_RIGHT_SUPER;
		default: return GLFW_KEY_UNKNOWN;
	}
}

static int translateMods(Uint16 m) {
	int mods = 0;
	if (m & KMOD_SHIFT) mods |= GLFW_MOD_SHIFT;
	if (m & KMOD_CTRL) mods |= GLFW_MOD_CONTROL;
	if (m & KMOD_ALT) mods |= GLFW_MOD_ALT;
	if (m & KMOD_GUI) mods |= GLFW_MOD_SUPER;
	if (m & KMOD_CAPS) mods |= GLFW_MOD_CAPS_LOCK;
	if (m & KMOD_NUM) mods |= GLFW_MOD_NUM_LOCK;
	return mods;
}

/* UTF-8 text from SDL_TEXTINPUT -> one char callback per code point */
static void emitText(GLFWwindow *win, const char *s) {
	const unsigned char *p = (const unsigned char *)s;
	while (*p) {
		unsigned int cp;
		int n;
		if (*p < 0x80) { cp = *p; n = 1; }
		else if ((*p & 0xe0) == 0xc0) { cp = *p & 0x1f; n = 2; }
		else if ((*p & 0xf0) == 0xe0) { cp = *p & 0x0f; n = 3; }
		else { cp = *p & 0x07; n = 4; }
		for (int i = 1; i < n; i++) {
			if ((p[i] & 0xc0) != 0x80) { n = i; break; }
			cp = (cp << 6) | (p[i] & 0x3f);
		}
		p += n;
		if (win->charCb)
			win->charCb(win, cp);
	}
}

/* ------------------------------------------------------------------------------------------ */
/* Mouse and touch                                                                             */

static void setCursor(GLFWwindow *win, double x, double y) {
	win->cursorX = x;
	win->cursorY = y;
	if (win->cursorPosCb)
		win->cursorPosCb(win, x, y);
}

static void sendButton(GLFWwindow *win, int button, int action) {
	win->buttons[button] = (action == GLFW_PRESS);
	if (win->buttonCb)
		win->buttonCb(win, button, action, win->mods);
}

static int findFinger(SDL_FingerID id) {
	for (int i = 0; i < T.count; i++)
		if (T.id[i] == id)
			return i;
	return -1;
}

static void touchCentroid(double *cx, double *cy, double *dist) {
	double x = 0, y = 0;
	for (int i = 0; i < T.count; i++) { x += T.x[i]; y += T.y[i]; }
	x /= T.count; y /= T.count;
	double d = 0;
	if (T.count >= 2)
		d = hypot(T.x[0] - T.x[1], T.y[0] - T.y[1]);
	*cx = x; *cy = y; *dist = d;
}

static void beginGesture(GLFWwindow *win) {
	if (T.pressed) {
		sendButton(win, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE);
		T.pressed = 0;
	}
	T.pending = 0;
	T.gesture = 1;
	T.zooming = 0;
	T.moved = 0;
	touchCentroid(&T.lastCx, &T.lastCy, &T.lastDist);
	T.startDist = T.lastDist;
	setCursor(win, T.lastCx, T.lastCy);
}

static void flushPendingPress(GLFWwindow *win) {
	if (T.pending) {
		T.pending = 0;
		setCursor(win, T.downX, T.downY);
		sendButton(win, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS);
		T.pressed = 1;
	}
}

/* Forget all fingers: release a held press, end any gesture. Used when our count disagrees with
 * SDL's (a lost "finger up" would otherwise leave every later touch looking like a gesture). */
static void resetTouch(GLFWwindow *win) {
	fprintf(stderr, "glfw-sdl: touch resync (tracked %d finger(s), SDL had fewer)\n", T.count);
	if (T.pressed) {
		sendButton(win, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE);
		T.pressed = 0;
	}
	T.count = 0;
	T.pending = 0;
	T.gesture = 0;
	T.zooming = 0;
	T.moved = 0;
}

static void handleFinger(GLFWwindow *win, const SDL_TouchFingerEvent *e) {
	double px = e->x * win->panelW, py = e->y * win->panelH, x, y;
	panelToWindow(G.touchRotation, win, px, py, &x, &y);

	if (e->type != SDL_FINGERMOTION)
		fprintf(stderr, "glfw-sdl: finger %lld %s at %.0f,%.0f (tracked %d, SDL %d)\n", (long long)e->fingerId,
			e->type == SDL_FINGERDOWN ? "down" : "up", x, y, T.count, SDL_GetNumTouchFingers(e->touchId));

	if (e->type == SDL_FINGERDOWN) {
		/* SDL's own finger list is the truth: if it holds only this finger, nothing else is down. */
		if (T.count > 0 && SDL_GetNumTouchFingers(e->touchId) <= 1)
			resetTouch(win);
		int existing = findFinger(e->fingerId);
		if (existing >= 0) {
			T.x[existing] = x;
			T.y[existing] = y;
			return;
		}
		if (T.count < MAX_FINGERS) {
			T.id[T.count] = e->fingerId;
			T.x[T.count] = x;
			T.y[T.count] = y;
			T.count++;
		}
		if (T.count == 1) {
			T.gesture = 0;
			T.pending = 1;
			T.downTime = SDL_GetTicks();
			T.downX = x;
			T.downY = y;
			setCursor(win, x, y);
		}
		else if (!T.gesture) {
			beginGesture(win);
		}
		return;
	}

	int i = findFinger(e->fingerId);
	if (i < 0)
		return;

	if (e->type == SDL_FINGERMOTION) {
		T.x[i] = x;
		T.y[i] = y;
		if (T.gesture) {
			T.moved = 1;   /* handled once per batch of events, in processGesture() */
		}
		else if (i == 0) {
			if (T.pending && hypot(x - T.downX, y - T.downY) > 8)
				flushPendingPress(win);
			if (!T.pending)
				setCursor(win, x, y);
		}
		return;
	}

	/* SDL_FINGERUP */
	if (SDL_GetNumTouchFingers(e->touchId) == 0 && T.count > 1) {
		/* SDL says the screen is clear but we still track others: we missed their "up" */
		int wasGesture = T.gesture;
		resetTouch(win);
		if (!wasGesture) {
			setCursor(win, x, y);
		}
		return;
	}
	for (int j = i; j < T.count - 1; j++) {
		T.id[j] = T.id[j + 1];
		T.x[j] = T.x[j + 1];
		T.y[j] = T.y[j + 1];
	}
	T.count--;
	if (T.gesture) {
		if (T.count == 0)
			T.gesture = 0;
		else {
			touchCentroid(&T.lastCx, &T.lastCy, &T.lastDist);
			T.startDist = T.lastDist;
			T.zooming = 0;
		}
		return;
	}
	/* single finger lifted: a quick tap sends press and release together */
	flushPendingPress(win);
	if (T.pressed) {
		setCursor(win, x, y);
		sendButton(win, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE);
		T.pressed = 0;
	}
}

/* Two-finger gesture, once per batch of touch events (fingers report one at a time, so handling
 * each event separately would see the spread wobble during a plain pan). */
static void processGesture(GLFWwindow *win) {
	if (!T.gesture || !T.moved)
		return;
	T.moved = 0;
	double cx, cy, dist;
	touchCentroid(&cx, &cy, &dist);
	double dx = cx - T.lastCx, dy = cy - T.lastCy;
	/* miRack multiplies scroll by 50 and works in UI units */
	if (win->scrollCb && (dx != 0 || dy != 0))
		win->scrollCb(win, dx / (50.0 * G.scale), dy / (50.0 * G.scale));
	if (T.count >= 2 && !T.zooming && T.startDist > 20 && fabs(dist / T.startDist - 1) > 0.08)
		T.zooming = 1;
	if (win->magnifyCb && T.zooming && T.lastDist > 20 && dist > 20 && dist != T.lastDist)
		win->magnifyCb(win, dist / T.lastDist, cx, cy);
	T.lastCx = cx; T.lastCy = cy; T.lastDist = dist;
	setCursor(win, cx, cy);
}

/* A finger that stays put long enough becomes a press (so knobs can be held and dragged). */
static void checkPendingTimeout(GLFWwindow *win) {
	if (T.pending && !T.gesture && SDL_GetTicks() - T.downTime >= G.tapMs)
		flushPendingPress(win);
}

static int sdlButtonToGlfw(Uint8 b) {
	switch (b) {
		case SDL_BUTTON_LEFT: return GLFW_MOUSE_BUTTON_LEFT;
		case SDL_BUTTON_RIGHT: return GLFW_MOUSE_BUTTON_RIGHT;
		case SDL_BUTTON_MIDDLE: return GLFW_MOUSE_BUTTON_MIDDLE;
		case SDL_BUTTON_X1: return GLFW_MOUSE_BUTTON_4;
		case SDL_BUTTON_X2: return GLFW_MOUSE_BUTTON_5;
		default: return -1;
	}
}

/* ------------------------------------------------------------------------------------------ */
/* Events                                                                                      */

static void handleEvent(GLFWwindow *win, const SDL_Event *e) {
	switch (e->type) {
		case SDL_QUIT:
			win->shouldClose = 1;
			break;
		case SDL_KEYDOWN:
		case SDL_KEYUP: {
			int key = translateKey(e->key.keysym.scancode);
			win->mods = translateMods(e->key.keysym.mod);
			int action = e->type == SDL_KEYUP ? GLFW_RELEASE : (e->key.repeat ? GLFW_REPEAT : GLFW_PRESS);
			if (key != GLFW_KEY_UNKNOWN)
				win->keys[key] = (action != GLFW_RELEASE);
			if (win->keyCb)
				win->keyCb(win, key, e->key.keysym.scancode, action, win->mods);
			break;
		}
		case SDL_TEXTINPUT:
			emitText(win, e->text.text);
			break;
		case SDL_MOUSEMOTION:
			if (e->motion.which != SDL_TOUCH_MOUSEID) {
				double x, y;
				panelToWindow(G.rotation, win, e->motion.x, e->motion.y, &x, &y);
				setCursor(win, x, y);
			}
			break;
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			if (e->button.which != SDL_TOUCH_MOUSEID) {
				int b = sdlButtonToGlfw(e->button.button);
				if (b >= 0)
					sendButton(win, b, e->type == SDL_MOUSEBUTTONDOWN ? GLFW_PRESS : GLFW_RELEASE);
			}
			break;
		case SDL_MOUSEWHEEL:
			if (e->wheel.which != SDL_TOUCH_MOUSEID && win->scrollCb) {
				double x = e->wheel.x, y = e->wheel.y;
				if (e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) { x = -x; y = -y; }
				win->scrollCb(win, x, y);
			}
			break;
		case SDL_FINGERDOWN:
		case SDL_FINGERMOTION:
		case SDL_FINGERUP:
			handleFinger(win, &e->tfinger);
			break;
		case SDL_DROPFILE:
			if (win->dropCb) {
				const char *paths[1] = {e->drop.file};
				win->dropCb(win, 1, paths);
			}
			SDL_free(e->drop.file);
			break;
		default:
			break;
	}
}

static void pumpEvents(int timeoutMs) {
	GLFWwindow *win = G.window;
	SDL_Event e;
	int got = timeoutMs > 0 ? SDL_WaitEventTimeout(&e, timeoutMs) : SDL_PollEvent(&e);
	while (got) {
		if (win)
			handleEvent(win, &e);
		got = SDL_PollEvent(&e);
	}
	if (win) {
		processGesture(win);
		checkPendingTimeout(win);
	}
}

/* ------------------------------------------------------------------------------------------ */
/* GLFW API                                                                                    */

GLFWAPI int glfwInit(void) {
	if (G.initialized)
		return GLFW_TRUE;
	const char *s;
	G.rotation = (s = getenv("MIRACK_ROTATION")) ? atoi(s) : 0;
	G.touchRotation = (s = getenv("MIRACK_TOUCH_ROTATION")) ? atoi(s) : G.rotation;
	G.scale = (s = getenv("MIRACK_SCALE")) ? (float)atof(s) : 1.f;
	if (G.scale <= 0.1f) G.scale = 1.f;
	G.tapMs = (s = getenv("MIRACK_TAP_MS")) ? (Uint32)atoi(s) : 70;

	/* We handle touch ourselves (rotation, gestures), so no synthetic mouse events from it. */
	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
	SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
	SDL_SetHint(SDL_HINT_VIDEO_DOUBLE_BUFFER, "1");
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_TIMER) != 0) {
		reportError(GLFW_PLATFORM_ERROR, SDL_GetError());
		return GLFW_FALSE;
	}
	G.timerOffset = SDL_GetPerformanceCounter();
	G.initialized = 1;
	return GLFW_TRUE;
}

GLFWAPI void glfwTerminate(void) {
	if (!G.initialized)
		return;
	if (G.window)
		glfwDestroyWindow(G.window);
	free(G.clipboard);
	G.clipboard = NULL;
	SDL_Quit();
	G.initialized = 0;
}

GLFWAPI GLFWerrorfun glfwSetErrorCallback(GLFWerrorfun cbfun) {
	GLFWerrorfun old = G.errorCb;
	G.errorCb = cbfun;
	return old;
}

GLFWAPI void glfwWindowHint(int hint, int value) {
	(void)hint; (void)value;   /* always a full-screen OpenGL ES 2 window */
}

GLFWAPI GLFWmonitor* glfwGetPrimaryMonitor(void) {
	return (GLFWmonitor *)&dummyMonitor;
}

GLFWAPI const GLFWvidmode* glfwGetVideoMode(GLFWmonitor* monitor) {
	(void)monitor;
	SDL_DisplayMode dm;
	if (SDL_GetCurrentDisplayMode(0, &dm) != 0 && SDL_GetDesktopDisplayMode(0, &dm) != 0) {
		reportError(GLFW_PLATFORM_ERROR, SDL_GetError());
		dm.w = 1280; dm.h = 800; dm.refresh_rate = 60;
	}
	int rotated = (G.rotation == 90 || G.rotation == 270);
	G.mode.width = rotated ? dm.h : dm.w;
	G.mode.height = rotated ? dm.w : dm.h;
	G.mode.redBits = G.mode.greenBits = G.mode.blueBits = 8;
	G.mode.refreshRate = dm.refresh_rate;
	return &G.mode;
}

GLFWAPI GLFWwindow* glfwCreateWindow(int width, int height, const char* title, GLFWmonitor* monitor, GLFWwindow* share) {
	(void)width; (void)height; (void)monitor; (void)share;
	if (G.window) {
		reportError(GLFW_PLATFORM_ERROR, "only one window is supported");
		return NULL;
	}
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
	SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);

	GLFWwindow *win = calloc(1, sizeof(GLFWwindow));
	win->sdl = SDL_CreateWindow(title ? title : "miRack", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
		0, 0, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_SHOWN);
	if (!win->sdl) {
		reportError(GLFW_PLATFORM_ERROR, SDL_GetError());
		free(win);
		return NULL;
	}
	win->gl = SDL_GL_CreateContext(win->sdl);
	if (!win->gl) {
		reportError(GLFW_API_UNAVAILABLE, SDL_GetError());
		SDL_DestroyWindow(win->sdl);
		free(win);
		return NULL;
	}
	SDL_GL_GetDrawableSize(win->sdl, &win->panelW, &win->panelH);
	int rotated = (G.rotation == 90 || G.rotation == 270);
	win->w = rotated ? win->panelH : win->panelW;
	win->h = rotated ? win->panelW : win->panelH;
	win->inputModes[GLFW_CURSOR - GLFW_CURSOR] = GLFW_CURSOR_NORMAL;
	G.window = win;
	fprintf(stderr, "glfw-sdl: video driver %s, panel %dx%d, rotation %d, window %dx%d, scale %.2f\n",
		SDL_GetCurrentVideoDriver(), win->panelW, win->panelH, G.rotation, win->w, win->h, G.scale);
	fprintf(stderr, "glfw-sdl: GL_RENDERER %s\n", (const char *)glGetString(GL_RENDERER));

	if (G.rotation == 90 || G.rotation == 180 || G.rotation == 270) {
		if (!setupRotation(win)) {
			fprintf(stderr, "glfw-sdl: rotation unavailable, drawing unrotated\n");
			G.rotation = 0;
			win->w = win->panelW;
			win->h = win->panelH;
		}
	}
	/* hide the pointer until a real mouse moves (SDL shows it again on motion) */
	SDL_ShowCursor(SDL_DISABLE);
	return win;
}

GLFWAPI void glfwDestroyWindow(GLFWwindow* window) {
	if (!window)
		return;
	if (window->fbo) {
		glDeleteFramebuffers(1, &window->fbo);
		glDeleteRenderbuffers(1, &window->fboStencil);
		glDeleteTextures(1, &window->fboTex);
		glDeleteBuffers(1, &window->blitVbo);
		glDeleteProgram(window->blitProg);
	}
	SDL_GL_DeleteContext(window->gl);
	SDL_DestroyWindow(window->sdl);
	if (G.window == window)
		G.window = NULL;
	free(window);
}

GLFWAPI void glfwMakeContextCurrent(GLFWwindow* window) {
	if (!window)
		return;
	SDL_GL_MakeCurrent(window->sdl, window->gl);
	glBindFramebuffer(GL_FRAMEBUFFER, window->fbo);   /* 0 when not rotating */
}

GLFWAPI void glfwSwapInterval(int interval) {
	SDL_GL_SetSwapInterval(interval);
}

GLFWAPI void glfwSwapBuffers(GLFWwindow* window) {
	if (window->fbo)
		blitRotated(window);
	else
		SDL_GL_SwapWindow(window->sdl);
}

GLFWAPI int glfwWindowShouldClose(GLFWwindow* window) { return window->shouldClose; }
GLFWAPI void glfwSetWindowShouldClose(GLFWwindow* window, int value) { window->shouldClose = value; }

GLFWAPI void glfwPollEvents(void) { pumpEvents(0); }

GLFWAPI void glfwWaitEventsTimeout(double timeout) {
	int ms = (int)(timeout * 1000.0);
	if (T.pending) {
		/* wake up in time to turn a held finger into a press */
		Uint32 left = G.tapMs - (SDL_GetTicks() - T.downTime);
		if ((int)left < ms) ms = (int)left;
	}
	pumpEvents(ms > 0 ? ms : 0);
}

GLFWAPI double glfwGetTime(void) {
	return (double)(SDL_GetPerformanceCounter() - G.timerOffset) / (double)SDL_GetPerformanceFrequency();
}

GLFWAPI void glfwGetWindowSize(GLFWwindow* window, int* width, int* height) {
	if (width) *width = window->w;
	if (height) *height = window->h;
}
GLFWAPI void glfwGetFramebufferSize(GLFWwindow* window, int* width, int* height) {
	glfwGetWindowSize(window, width, height);
}
GLFWAPI void glfwGetWindowContentScale(GLFWwindow* window, float* xscale, float* yscale) {
	(void)window;
	if (xscale) *xscale = G.scale;
	if (yscale) *yscale = G.scale;
}
GLFWAPI void glfwGetWindowPos(GLFWwindow* window, int* xpos, int* ypos) {
	(void)window;
	if (xpos) *xpos = 0;
	if (ypos) *ypos = 0;
}
GLFWAPI void glfwSetWindowPos(GLFWwindow* window, int xpos, int ypos) { (void)window; (void)xpos; (void)ypos; }
GLFWAPI void glfwSetWindowSize(GLFWwindow* window, int width, int height) { (void)window; (void)width; (void)height; }
GLFWAPI void glfwSetWindowSizeLimits(GLFWwindow* window, int a, int b, int c, int d) { (void)window; (void)a; (void)b; (void)c; (void)d; }
GLFWAPI void glfwSetWindowTitle(GLFWwindow* window, const char* title) { (void)window; (void)title; }

GLFWAPI int glfwGetWindowAttrib(GLFWwindow* window, int attrib) {
	(void)window;
	switch (attrib) {
		case GLFW_VISIBLE: return GLFW_TRUE;
		case GLFW_FOCUSED: return GLFW_TRUE;
		case GLFW_MAXIMIZED: return GLFW_TRUE;
		case GLFW_ICONIFIED: return GLFW_FALSE;
		default: return GLFW_FALSE;
	}
}

GLFWAPI void glfwSetInputMode(GLFWwindow* window, int mode, int value) {
	if (mode >= GLFW_CURSOR && mode < GLFW_CURSOR + 8)
		window->inputModes[mode - GLFW_CURSOR] = value;
}
GLFWAPI int glfwGetInputMode(GLFWwindow* window, int mode) {
	if (mode >= GLFW_CURSOR && mode < GLFW_CURSOR + 8)
		return window->inputModes[mode - GLFW_CURSOR];
	return 0;
}

GLFWAPI int glfwGetKey(GLFWwindow* window, int key) {
	if (key < 0 || key > GLFW_KEY_LAST)
		return GLFW_RELEASE;
	return window->keys[key] ? GLFW_PRESS : GLFW_RELEASE;
}
GLFWAPI int glfwGetMouseButton(GLFWwindow* window, int button) {
	if (button < 0 || button > GLFW_MOUSE_BUTTON_LAST)
		return GLFW_RELEASE;
	return window->buttons[button] ? GLFW_PRESS : GLFW_RELEASE;
}
GLFWAPI void glfwGetCursorPos(GLFWwindow* window, double* xpos, double* ypos) {
	if (xpos) *xpos = window->cursorX;
	if (ypos) *ypos = window->cursorY;
}
GLFWAPI void glfwSetCursorPos(GLFWwindow* window, double xpos, double ypos) {
	window->cursorX = xpos;
	window->cursorY = ypos;
}
GLFWAPI void glfwSetCursor(GLFWwindow* window, GLFWcursor* cursor) { (void)window; (void)cursor; }

GLFWAPI const char* glfwGetClipboardString(GLFWwindow* window) {
	(void)window;
	return G.clipboard;
}
GLFWAPI void glfwSetClipboardString(GLFWwindow* window, const char* string) {
	(void)window;
	free(G.clipboard);
	G.clipboard = string ? strdup(string) : NULL;
}

GLFWAPI GLFWkeyfun glfwSetKeyCallback(GLFWwindow* w, GLFWkeyfun f) { GLFWkeyfun o = w->keyCb; w->keyCb = f; return o; }
GLFWAPI GLFWcharfun glfwSetCharCallback(GLFWwindow* w, GLFWcharfun f) { GLFWcharfun o = w->charCb; w->charCb = f; return o; }
GLFWAPI GLFWmousebuttonfun glfwSetMouseButtonCallback(GLFWwindow* w, GLFWmousebuttonfun f) { GLFWmousebuttonfun o = w->buttonCb; w->buttonCb = f; return o; }
GLFWAPI GLFWcursorposfun glfwSetCursorPosCallback(GLFWwindow* w, GLFWcursorposfun f) { GLFWcursorposfun o = w->cursorPosCb; w->cursorPosCb = f; return o; }
GLFWAPI GLFWcursorenterfun glfwSetCursorEnterCallback(GLFWwindow* w, GLFWcursorenterfun f) { GLFWcursorenterfun o = w->cursorEnterCb; w->cursorEnterCb = f; return o; }
GLFWAPI GLFWscrollfun glfwSetScrollCallback(GLFWwindow* w, GLFWscrollfun f) { GLFWscrollfun o = w->scrollCb; w->scrollCb = f; return o; }
GLFWAPI GLFWdropfun glfwSetDropCallback(GLFWwindow* w, GLFWdropfun f) { GLFWdropfun o = w->dropCb; w->dropCb = f; return o; }
GLFWAPI GLFWwindowsizefun glfwSetWindowSizeCallback(GLFWwindow* w, GLFWwindowsizefun f) { GLFWwindowsizefun o = w->sizeCb; w->sizeCb = f; return o; }

GLFWmagnifyfun_mpc glfwMpcSetMagnifyCallback(GLFWwindow* w, GLFWmagnifyfun_mpc f) { GLFWmagnifyfun_mpc o = w->magnifyCb; w->magnifyCb = f; return o; }

/* No joystick support. */
GLFWAPI int glfwJoystickPresent(int jid) { (void)jid; return GLFW_FALSE; }
GLFWAPI const float* glfwGetJoystickAxes(int jid, int* count) { (void)jid; if (count) *count = 0; return NULL; }
GLFWAPI const unsigned char* glfwGetJoystickButtons(int jid, int* count) { (void)jid; if (count) *count = 0; return NULL; }
GLFWAPI const char* glfwGetJoystickName(int jid) { (void)jid; return NULL; }
