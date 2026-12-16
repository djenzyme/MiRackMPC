#pragma once
/* MPC extensions to the GLFW-on-SDL2 layer (src/mpc/glfw_sdl.c). */
#ifdef __cplusplus
extern "C" {
#endif

/* Called during a two-finger pinch: scale is the change since the last call (>1 = fingers apart),
 * (x, y) the point between the fingers in window coordinates. */
typedef void (*GLFWmagnifyfun_mpc)(GLFWwindow *window, double scale, double x, double y);
GLFWmagnifyfun_mpc glfwMpcSetMagnifyCallback(GLFWwindow *window, GLFWmagnifyfun_mpc cbfun);

#ifdef __cplusplus
}
#endif
