#include <math.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <sys/mman.h>
#include <unistd.h>

#include <wayland-client.h>
#include <wayland-egl.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>
#include <xkbcommon/xkbcommon.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include "xdg-shell.h"
#include "pointer-constraints.h"
#include "relative-pointer.h"

static PFNGLACTIVETEXTUREPROC           glActiveTexture;
static PFNGLATTACHSHADERPROC            glAttachShader;
static PFNGLBINDBUFFERPROC              glBindBuffer;
static PFNGLBINDTEXTUREPROC             glBindTexture;
static PFNGLBINDVERTEXARRAYPROC         glBindVertexArray;
static PFNGLBUFFERDATAPROC              glBufferData;
static PFNGLCLEARPROC                   glClear;
static PFNGLCLEARCOLORPROC              glClearColor;
static PFNGLCOMPILESHADERPROC           glCompileShader;
static PFNGLCREATEPROGRAMPROC           glCreateProgram;
static PFNGLCREATESHADERPROC            glCreateShader;
static PFNGLDELETEBUFFERSPROC           glDeleteBuffers;
static PFNGLDELETEPROGRAMPROC           glDeleteProgram;
static PFNGLDELETESHADERPROC            glDeleteShader;
static PFNGLDELETETEXTURESPROC          glDeleteTextures;
static PFNGLDELETEVERTEXARRAYSPROC      glDeleteVertexArrays;
static PFNGLDRAWARRAYSPROC              glDrawArrays;
static PFNGLDRAWELEMENTSPROC            glDrawElements;
static PFNGLENABLEPROC                  glEnable;
static PFNGLENABLEVERTEXATTRIBARRAYPROC glEnableVertexAttribArray;
static PFNGLGENERATEMIPMAPPROC          glGenerateMipmap;
static PFNGLGENBUFFERSPROC              glGenBuffers;
static PFNGLGENTEXTURESPROC             glGenTextures;
static PFNGLGENVERTEXARRAYSPROC         glGenVertexArrays;
static PFNGLGETPROGRAMIVPROC            glGetProgramiv;
static PFNGLGETPROGRAMINFOLOGPROC       glGetProgramInfoLog;
static PFNGLGETSHADERINFOLOGPROC        glGetShaderInfoLog;
static PFNGLGETSHADERIVPROC             glGetShaderiv;
static PFNGLGETUNIFORMLOCATIONPROC      glGetUniformLocation;
static PFNGLLINKPROGRAMPROC             glLinkProgram;
static PFNGLSHADERSOURCEPROC            glShaderSource;
static PFNGLTEXIMAGE2DPROC              glTexImage2D;
static PFNGLTEXPARAMETERIPROC           glTexParameteri;
static PFNGLUNIFORM1FPROC               glUniform1f;
static PFNGLUNIFORM1IPROC               glUniform1i;
static PFNGLUNIFORM4FPROC               glUniform4f;
static PFNGLUNIFORMMATRIX4FVPROC        glUniformMatrix4fv;
static PFNGLUSEPROGRAMPROC              glUseProgram;
static PFNGLVERTEXATTRIBPOINTERPROC     glVertexAttribPointer;
static PFNGLVIEWPORTPROC                glViewport;

typedef struct {
	struct {
		struct wl_display                      *display;
		struct wl_registry                     *registry;
		struct wl_compositor                   *compositor;
		struct wl_surface                      *surface;
		struct xdg_wm_base                     *xdg_wm_base;
		struct xdg_surface                     *xdg_surface;
		struct xdg_toplevel                    *xdg_toplevel;
		struct wl_egl_window                   *egl_window;
		struct wl_seat                         *seat;
		struct wl_keyboard                     *keyboard;
		struct wl_pointer                      *pointer;
		struct zwp_pointer_constraints_v1      *pointer_constraints;
		struct zwp_locked_pointer_v1           *locked_pointer;
		struct zwp_relative_pointer_manager_v1 *relative_pointer_manager;
		struct zwp_relative_pointer_v1         *relative_pointer;
	} wl;
	struct {
		EGLDisplay display;
		EGLConfig  config;
		EGLContext context;
		EGLSurface surface;
	} egl;
	struct {
		struct xkb_state   *state;
		struct xkb_context *context;
		struct xkb_keymap  *keymap;
	} xkb;

	bool closed;
	int width, height;
	int pending_width, pending_height;

	struct {
		glm::vec3 pos;
		glm::vec3 front;
		glm::vec3 up;
		float     yaw;
		float     pitch;
		float     fov;
	} camera;

	float delta_time;
	float last_time;

	struct {
		double last_x;
		double last_y;
		double x;
		double y;
	} pointer;
} Client;

static void
xdg_toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height, struct wl_array *states)
{
	Client *client = (Client *)data;
	if (width > 0 && height > 0) {
		client->pending_width = width;
		client->pending_height = height;
	}
}

static void
xdg_toplevel_close(void *data, struct xdg_toplevel *toplevel)
{
	Client *client = (Client *)data;
	client->closed = true;
}

static const struct xdg_toplevel_listener
xdg_toplevel_listener = {
	.configure        = xdg_toplevel_configure,
	.close            = xdg_toplevel_close,
	.configure_bounds = 0,                      // version 4
	.wm_capabilities  = 0                       // version 5
};

static void
xdg_surface_configure(void *data, struct xdg_surface *surface, uint32_t serial)
{
	Client *client = (Client *)data;
	xdg_surface_ack_configure(surface, serial);
	if (client->pending_width != client->width || client->pending_height != client->height) {
		client->width = client->pending_width;
		client->height = client->pending_height;
		if (client->wl.egl_window && glViewport) {
			wl_egl_window_resize(client->wl.egl_window, client->width, client->height, 0, 0);
			glViewport(0, 0, client->width, client->height);
		}
	}
}

static const struct xdg_surface_listener
xdg_surface_listener = {
	.configure = xdg_surface_configure
};

static void
xdg_wm_base_ping(void *data, struct xdg_wm_base *xdg_wm_base, uint32_t serial)
{
	xdg_wm_base_pong(xdg_wm_base, serial);
}

static const struct xdg_wm_base_listener
xdg_wm_base_listener = {
	.ping = xdg_wm_base_ping
};

static void
keyboard_keymap(void *data, struct wl_keyboard *keyboard, uint32_t format, int32_t fd, uint32_t size)
{
	if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
		return;
	}

	Client *client = (Client *)data;

	char *keymap = (char *)mmap(0, size, PROT_READ, MAP_SHARED, fd, 0);
	assert(keymap != MAP_FAILED);

	struct xkb_keymap *xkb_keymap = xkb_keymap_new_from_string(client->xkb.context, keymap, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);

	munmap(keymap, size);
	close(fd);

	struct xkb_state *xkb_state = xkb_state_new(xkb_keymap);
	// TODO: Are these null checks necessary?
	if (client->xkb.keymap) xkb_keymap_unref(client->xkb.keymap);
	if (client->xkb.state)  xkb_state_unref(client->xkb.state);
	client->xkb.keymap = xkb_keymap;
	client->xkb.state  = xkb_state;
}

static void
keyboard_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface, struct wl_array *keys)
{
}

static void
keyboard_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface)
{
}

static void
keyboard_key(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t time, uint32_t key, uint32_t state)
{
	Client *client = (Client *)data;

	uint32_t keycode = key + 8;
	xkb_keysym_t sym = xkb_state_key_get_one_sym(client->xkb.state, keycode);

	// TODO: This is technically wrong because the key event occurs independently of
	// frame boundaries. Inputs need to be buffered and processed at frame boundaries.
	float camera_speed = 2.5f * client->delta_time;

	// TODO: key repeat

	switch (sym) {
	case XKB_KEY_Escape: {
		if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
			client->closed = true;
		}
		break;
	}
	case XKB_KEY_w: {
		if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
			client->camera.pos += camera_speed * client->camera.front;
		}
		break;
	}
	case XKB_KEY_r: {
		if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
			client->camera.pos -= camera_speed * client->camera.front;
		}
		break;
	}
	case XKB_KEY_a: {
		if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
			client->camera.pos -= camera_speed * glm::normalize(glm::cross(client->camera.front, client->camera.up));
		}
		break;
	}
	case XKB_KEY_s: {
		if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
			client->camera.pos += camera_speed * glm::normalize(glm::cross(client->camera.front, client->camera.up));
		}
		break;
	}
	}
}

static void
keyboard_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t mods_depressed, uint32_t mods_latched, uint32_t mods_locked, uint32_t group)
{
	Client *client = (Client *)data;
	xkb_state_update_mask(client->xkb.state, mods_depressed, mods_latched, mods_locked, 0, 0, group);
}

static void
keyboard_repeat_info(void *data, struct wl_keyboard *keyboard, int32_t rate, int32_t delay)
{
}

static const struct wl_keyboard_listener
keyboard_listener = {
	.keymap      = keyboard_keymap,
	.enter       = keyboard_enter,
	.leave       = keyboard_leave,
	.key         = keyboard_key,
	.modifiers   = keyboard_modifiers,
	.repeat_info = keyboard_repeat_info
};

static void
pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y)
{
	Client *client = (Client *)data;
	client->pointer.last_x = client->pointer.x = wl_fixed_to_double(x);
	client->pointer.last_y = client->pointer.y = wl_fixed_to_double(y);
	wl_pointer_set_cursor(pointer, serial, 0, 0, 0);
}

static void
pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface)
{
}

static void
pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
	// No motion events will be sent while the pointer is locked.
}

static void
pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial, uint32_t time, uint32_t button, uint32_t state)
{
}

static void
pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis, wl_fixed_t value)
{
	Client *client = (Client *)data;
	if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
		// TODO: This is supposed to be done in the frame event.
		client->camera.fov += wl_fixed_to_double(value);
		if (client->camera.fov < 1.0f)  client->camera.fov = 1.0f;
		if (client->camera.fov > 45.0f) client->camera.fov = 45.0f;
	}
}

static void
pointer_frame(void *data, struct wl_pointer *pointer)
{
	Client *client = (Client *)data;

	float x_offset = client->pointer.x - client->pointer.last_x;
	float y_offset = client->pointer.last_y - client->pointer.y;
	client->pointer.last_x = client->pointer.x;
	client->pointer.last_y = client->pointer.y;

	float sens = 0.1f;
	x_offset *= sens;
	y_offset *= sens;

	client->camera.yaw   += x_offset;
	client->camera.pitch += y_offset;

	if (client->camera.pitch >  89.0f) client->camera.pitch =  89.0f;
	if (client->camera.pitch < -89.0f) client->camera.pitch = -89.0f;

	glm::vec3 direction;
	direction.x = cosf(glm::radians(client->camera.yaw)) * cosf(glm::radians(client->camera.pitch));
	direction.y = sinf(glm::radians(client->camera.pitch));
	direction.z = sinf(glm::radians(client->camera.yaw)) * cosf(glm::radians(client->camera.pitch));
	client->camera.front = glm::normalize(direction);
}

static void
pointer_axis_source(void *data, struct wl_pointer *pointer, uint32_t source)
{
}

static void
pointer_axis_stop(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis)
{
}

static void
pointer_axis_discrete(void *data, struct wl_pointer *pointer, uint32_t axis, int32_t discrete)
{
}

static const struct wl_pointer_listener
pointer_listener = {
	.enter                   = pointer_enter,
	.leave                   = pointer_leave,
	.motion                  = pointer_motion,
	.button                  = pointer_button,
	.axis                    = pointer_axis,
	.frame                   = pointer_frame,
	.axis_source             = pointer_axis_source,
	.axis_stop               = pointer_axis_stop,
	.axis_discrete           = pointer_axis_discrete, // deprecated since version 8
	.axis_value120           = 0,                     // version 8
	.axis_relative_direction = 0,                     // version 9
	.warp                    = 0                      // version 11
};

static void
locked_pointer_locked(void *data, struct zwp_locked_pointer_v1 *pointer)
{
}

static void
locked_pointer_unlocked(void *data, struct zwp_locked_pointer_v1 *pointer)
{
}

static const struct zwp_locked_pointer_v1_listener
locked_pointer_listener = {
	.locked   = locked_pointer_locked,
	.unlocked = locked_pointer_unlocked
};

static void
relative_pointer_relative_motion(void *data, struct zwp_relative_pointer_v1 *pointer, uint32_t utime_hi, uint32_t utime_lo, wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t dx_unaccel, wl_fixed_t dy_unaccel)
{
	Client *client = (Client *)data;
	client->pointer.x += wl_fixed_to_double(dx);
	client->pointer.y += wl_fixed_to_double(dy);
}

static const struct zwp_relative_pointer_v1_listener
relative_pointer_listener = {
	.relative_motion = relative_pointer_relative_motion
};

static void
seat_capabilities(void *data, struct wl_seat *seat, uint32_t capabilities)
{
	Client *client = (Client *)data;

	bool have_keyboard = capabilities & WL_SEAT_CAPABILITY_KEYBOARD;
	if (have_keyboard && !client->wl.keyboard) {
		client->wl.keyboard = wl_seat_get_keyboard(seat);
		wl_keyboard_add_listener(client->wl.keyboard, &keyboard_listener, client);
	} else if (!have_keyboard && client->wl.keyboard) {
		wl_keyboard_release(client->wl.keyboard);
		client->wl.keyboard = 0;
	}

	bool have_pointer = capabilities & WL_SEAT_CAPABILITY_POINTER;
	if (have_pointer && !client->wl.pointer) {
		client->wl.pointer = wl_seat_get_pointer(client->wl.seat);
		wl_pointer_add_listener(client->wl.pointer, &pointer_listener, client);
		client->wl.locked_pointer = zwp_pointer_constraints_v1_lock_pointer(client->wl.pointer_constraints, client->wl.surface, client->wl.pointer, 0, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
		zwp_locked_pointer_v1_add_listener(client->wl.locked_pointer, &locked_pointer_listener, 0);
		client->wl.relative_pointer = zwp_relative_pointer_manager_v1_get_relative_pointer(client->wl.relative_pointer_manager, client->wl.pointer);
		zwp_relative_pointer_v1_add_listener(client->wl.relative_pointer, &relative_pointer_listener, client);
	} else if (!have_pointer && client->wl.pointer) {
		zwp_relative_pointer_v1_destroy(client->wl.relative_pointer);
		zwp_locked_pointer_v1_destroy(client->wl.locked_pointer);
		wl_pointer_release(client->wl.pointer);
		client->wl.pointer = 0;
	}
}

static void
seat_name(void *data, struct wl_seat *seat, const char *name)
{
}

static const struct wl_seat_listener
seat_listener = {
	.capabilities = seat_capabilities,
	.name         = seat_name
};

static void
registry_global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
	Client *client = (Client *)data;
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		client->wl.compositor = (struct wl_compositor *)wl_registry_bind(registry, name, &wl_compositor_interface, 1);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		client->wl.xdg_wm_base = (struct xdg_wm_base *)wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
		xdg_wm_base_add_listener(client->wl.xdg_wm_base, &xdg_wm_base_listener, 0);
	} else if (strcmp(interface, wl_seat_interface.name) == 0) {
		client->wl.seat = (struct wl_seat *)wl_registry_bind(registry, name, &wl_seat_interface, 5);
		wl_seat_add_listener(client->wl.seat, &seat_listener, client);
	} else if (strcmp(interface, zwp_pointer_constraints_v1_interface.name) == 0) {
		client->wl.pointer_constraints = (struct zwp_pointer_constraints_v1 *)wl_registry_bind(registry, name, &zwp_pointer_constraints_v1_interface, 1);
	} else if (strcmp(interface, zwp_relative_pointer_manager_v1_interface.name) == 0) {
		client->wl.relative_pointer_manager = (struct zwp_relative_pointer_manager_v1 *)wl_registry_bind(registry, name, &zwp_relative_pointer_manager_v1_interface, 1);
	}
}

static void
registry_global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
}

static const struct wl_registry_listener
registry_listener = {
	.global        = registry_global,
	.global_remove = registry_global_remove
};

static const char *vertex_shader_source =
	"#version 330 core\n"
	"layout (location = 0) in vec3 aPos;\n"
	"layout (location = 1) in vec2 aTexCoord;\n"
	"out vec2 texCoord;\n"
	"uniform mat4 model;\n"
	"uniform mat4 view;\n"
	"uniform mat4 projection;\n"
	"void main()\n"
	"{\n"
	"gl_Position = projection * view * model * vec4(aPos, 1.0);\n"
	"texCoord = aTexCoord;\n"
	"}";

static const char *fragment_shader_source =
	"#version 330 core\n"
	"in vec2 texCoord;\n"
	"out vec4 fragColor;\n"
	"uniform sampler2D tex1;\n"
	"uniform sampler2D tex2;\n"
	"void main()\n"
	"{\n"
	"fragColor = mix(texture(tex1, texCoord), texture(tex2, texCoord), 0.2);\n"
	"}";

static float gettime(void)
{
	struct timespec t;
	int rc = clock_gettime(CLOCK_MONOTONIC, &t);
	assert(rc == 0);
	return (float)t.tv_sec + (float)t.tv_nsec/1e9;
}

int
main(void)
{
	Client client = {};
	client.width  = client.pending_width  = 800;
	client.height = client.pending_height = 600;

	client.camera.pos   = glm::vec3(0.0f, 0.0f,  3.0f);
	client.camera.front = glm::vec3(0.0f, 0.0f, -1.0f);
	client.camera.up    = glm::vec3(0.0f, 1.0f,  0.0f);
	client.camera.yaw   = -90.0f;
	client.camera.fov   = 45.0f;

	/* xkb */

	client.xkb.context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);

	/* wayland */

	client.wl.display = wl_display_connect(0);
	if (!client.wl.display) {
		fprintf(stderr, "wl_display_connect\n");
		exit(1);
	}

	client.wl.registry = wl_display_get_registry(client.wl.display);
	wl_registry_add_listener(client.wl.registry, &registry_listener, &client);

	wl_display_roundtrip(client.wl.display);

	if (!client.wl.compositor || !client.wl.xdg_wm_base || !client.wl.seat || !client.wl.pointer_constraints || !client.wl.relative_pointer_manager) {
		fprintf(stderr, "missing globals\n");
		exit(1);
	}

	client.wl.surface = wl_compositor_create_surface(client.wl.compositor);
	client.wl.xdg_surface = xdg_wm_base_get_xdg_surface(client.wl.xdg_wm_base, client.wl.surface);
	xdg_surface_add_listener(client.wl.xdg_surface, &xdg_surface_listener, &client);
	client.wl.xdg_toplevel = xdg_surface_get_toplevel(client.wl.xdg_surface);
	xdg_toplevel_add_listener(client.wl.xdg_toplevel, &xdg_toplevel_listener, &client);
	xdg_toplevel_set_title(client.wl.xdg_toplevel, "LearnOpenGL");
	wl_surface_commit(client.wl.surface);
	wl_display_roundtrip(client.wl.display);

	/* egl */

	EGLBoolean res;

	client.egl.display = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, client.wl.display, 0);
	assert(client.egl.display != EGL_NO_DISPLAY);
	res = eglInitialize(client.egl.display, 0, 0);
	assert(res == EGL_TRUE);
	res = eglBindAPI(EGL_OPENGL_API);
	assert(res == EGL_TRUE);

	const EGLint egl_config_attrs[] = {
        EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_RED_SIZE,        8,
		EGL_GREEN_SIZE,      8,
		EGL_BLUE_SIZE,       8,
		EGL_ALPHA_SIZE,      8,
        EGL_DEPTH_SIZE,      24,
        EGL_NONE
	};
	EGLint config_count;
	res = eglChooseConfig(client.egl.display, egl_config_attrs, &client.egl.config, 1, &config_count);
	assert(res == EGL_TRUE && config_count > 0);

	const EGLint egl_context_attrs[] = {
        EGL_CONTEXT_MAJOR_VERSION,       3,
        EGL_CONTEXT_MINOR_VERSION,       3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_NONE
	};
	client.egl.context = eglCreateContext(client.egl.display, client.egl.config, EGL_NO_CONTEXT, egl_context_attrs);
	assert(client.egl.context != EGL_NO_CONTEXT);

	client.wl.egl_window = wl_egl_window_create(client.wl.surface, client.width, client.height);
	assert(client.wl.egl_window);
    client.egl.surface = eglCreatePlatformWindowSurface(client.egl.display, client.egl.config, client.wl.egl_window, 0);
	assert(client.egl.surface != EGL_NO_SURFACE);
	res = eglMakeCurrent(client.egl.display, client.egl.surface, client.egl.surface, client.egl.context);
    assert(res == EGL_TRUE);
	res = eglSwapInterval(client.egl.display, 1);
    assert(res == EGL_TRUE);

	/* load gl functions */

	// TODO: Loop and check function pointers not null.
	glActiveTexture           = (PFNGLACTIVETEXTUREPROC)eglGetProcAddress("glActiveTexture");
	glAttachShader            = (PFNGLATTACHSHADERPROC)eglGetProcAddress("glAttachShader");
	glBindBuffer              = (PFNGLBINDBUFFERPROC)eglGetProcAddress("glBindBuffer");
	glBindTexture             = (PFNGLBINDTEXTUREPROC)eglGetProcAddress("glBindTexture");
	glBindVertexArray         = (PFNGLBINDVERTEXARRAYPROC)eglGetProcAddress("glBindVertexArray");
	glBufferData              = (PFNGLBUFFERDATAPROC)eglGetProcAddress("glBufferData");
	glClear                   = (PFNGLCLEARPROC)eglGetProcAddress("glClear");
	glClearColor              = (PFNGLCLEARCOLORPROC)eglGetProcAddress("glClearColor");
	glCompileShader           = (PFNGLCOMPILESHADERPROC)eglGetProcAddress("glCompileShader");
	glCreateProgram           = (PFNGLCREATEPROGRAMPROC)eglGetProcAddress("glCreateProgram");
	glCreateShader            = (PFNGLCREATESHADERPROC)eglGetProcAddress("glCreateShader");
	glDeleteBuffers           = (PFNGLDELETEBUFFERSPROC)eglGetProcAddress("glDeleteBuffers");
	glDeleteProgram           = (PFNGLDELETEPROGRAMPROC)eglGetProcAddress("glDeleteProgram");
	glDeleteShader            = (PFNGLDELETESHADERPROC)eglGetProcAddress("glDeleteShader");
	glDeleteTextures          = (PFNGLDELETETEXTURESPROC)eglGetProcAddress("glDeleteTextures");
	glDeleteVertexArrays      = (PFNGLDELETEVERTEXARRAYSPROC)eglGetProcAddress("glDeleteVertexArrays");
	glDrawArrays              = (PFNGLDRAWARRAYSPROC)eglGetProcAddress("glDrawArrays");
	glDrawElements            = (PFNGLDRAWELEMENTSPROC)eglGetProcAddress("glDrawElements");
	glEnable                  = (PFNGLENABLEPROC)eglGetProcAddress("glEnable");
	glEnableVertexAttribArray = (PFNGLENABLEVERTEXATTRIBARRAYPROC)eglGetProcAddress("glEnableVertexAttribArray");
	glGenerateMipmap          = (PFNGLGENERATEMIPMAPPROC)eglGetProcAddress("glGenerateMipmap");
	glGenBuffers              = (PFNGLGENBUFFERSPROC)eglGetProcAddress("glGenBuffers");
	glGenTextures             = (PFNGLGENTEXTURESPROC)eglGetProcAddress("glGenTextures");
	glGenVertexArrays         = (PFNGLGENVERTEXARRAYSPROC)eglGetProcAddress("glGenVertexArrays");
	glGetProgramiv            = (PFNGLGETPROGRAMIVPROC)eglGetProcAddress("glGetProgramiv");
	glGetProgramInfoLog       = (PFNGLGETPROGRAMINFOLOGPROC)eglGetProcAddress("glGetProgramInfoLog");
	glGetShaderInfoLog        = (PFNGLGETSHADERINFOLOGPROC)eglGetProcAddress("glGetShaderInfoLog");
	glGetShaderiv             = (PFNGLGETSHADERIVPROC)eglGetProcAddress("glGetShaderiv");
	glGetUniformLocation      = (PFNGLGETUNIFORMLOCATIONPROC)eglGetProcAddress("glGetUniformLocation");
	glLinkProgram             = (PFNGLLINKPROGRAMPROC)eglGetProcAddress("glLinkProgram");
	glShaderSource            = (PFNGLSHADERSOURCEPROC)eglGetProcAddress("glShaderSource");
	glTexImage2D              = (PFNGLTEXIMAGE2DPROC)eglGetProcAddress("glTexImage2D");
	glTexParameteri           = (PFNGLTEXPARAMETERIPROC)eglGetProcAddress("glTexParameteri");
	glUniform1f               = (PFNGLUNIFORM1FPROC)eglGetProcAddress("glUniform1f");
	glUniform1i               = (PFNGLUNIFORM1IPROC)eglGetProcAddress("glUniform1i");
	glUniform4f               = (PFNGLUNIFORM4FPROC)eglGetProcAddress("glUniform4f");
	glUniformMatrix4fv        = (PFNGLUNIFORMMATRIX4FVPROC)eglGetProcAddress("glUniformMatrix4fv");
	glUseProgram              = (PFNGLUSEPROGRAMPROC)eglGetProcAddress("glUseProgram");
	glVertexAttribPointer     = (PFNGLVERTEXATTRIBPOINTERPROC)eglGetProcAddress("glVertexAttribPointer");
	glViewport                = (PFNGLVIEWPORTPROC)eglGetProcAddress("glViewport");

	/* global opengl state */

	glEnable(GL_DEPTH_TEST);

	/* vertex shader and fragment shader */

	int success;
	unsigned int vertex_shader = glCreateShader(GL_VERTEX_SHADER);
	glShaderSource(vertex_shader, 1, &vertex_shader_source, 0);
	glCompileShader(vertex_shader);
	glGetShaderiv(vertex_shader, GL_COMPILE_STATUS, &success);
	if (!success) {
		fprintf(stderr, "failed to compile vertex shader\n");
		exit(1);
	}
	unsigned int fragment_shader = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(fragment_shader, 1, &fragment_shader_source, 0);
	glCompileShader(fragment_shader);
	glGetShaderiv(fragment_shader, GL_COMPILE_STATUS, &success);
	if (!success) {
		fprintf(stderr, "failed to compile fragment shader\n");
		exit(1);
	}
	unsigned int shader_program = glCreateProgram();
	glAttachShader(shader_program, vertex_shader);
	glAttachShader(shader_program, fragment_shader);
	glLinkProgram(shader_program);
	glGetProgramiv(shader_program, GL_LINK_STATUS, &success);
	if (!success) {
		fprintf(stderr, "failed to link shaders\n");
		exit(1);
	}
	glDeleteShader(vertex_shader);
	glDeleteShader(fragment_shader);

	/* configure vertex attributes */

	float vertices[] = {
		-0.5f, -0.5f, -0.5f, 0.0f, 0.0f,
		 0.5f, -0.5f, -0.5f, 1.0f, 0.0f,
		 0.5f,  0.5f, -0.5f, 1.0f, 1.0f,
		 0.5f,  0.5f, -0.5f, 1.0f, 1.0f,
		-0.5f,  0.5f, -0.5f, 0.0f, 1.0f,
		-0.5f, -0.5f, -0.5f, 0.0f, 0.0f,
		-0.5f, -0.5f,  0.5f, 0.0f, 0.0f,
		 0.5f, -0.5f,  0.5f, 1.0f, 0.0f,
		 0.5f,  0.5f,  0.5f, 1.0f, 1.0f,
		 0.5f,  0.5f,  0.5f, 1.0f, 1.0f,
		-0.5f,  0.5f,  0.5f, 0.0f, 1.0f,
		-0.5f, -0.5f,  0.5f, 0.0f, 0.0f,
		-0.5f,  0.5f,  0.5f, 1.0f, 0.0f,
		-0.5f,  0.5f, -0.5f, 1.0f, 1.0f,
		-0.5f, -0.5f, -0.5f, 0.0f, 1.0f,
		-0.5f, -0.5f, -0.5f, 0.0f, 1.0f,
		-0.5f, -0.5f,  0.5f, 0.0f, 0.0f,
		-0.5f,  0.5f,  0.5f, 1.0f, 0.0f,
		 0.5f,  0.5f,  0.5f, 1.0f, 0.0f,
		 0.5f,  0.5f, -0.5f, 1.0f, 1.0f,
		 0.5f, -0.5f, -0.5f, 0.0f, 1.0f,
		 0.5f, -0.5f, -0.5f, 0.0f, 1.0f,
		 0.5f, -0.5f,  0.5f, 0.0f, 0.0f,
		 0.5f,  0.5f,  0.5f, 1.0f, 0.0f,
		-0.5f, -0.5f, -0.5f, 0.0f, 1.0f,
		 0.5f, -0.5f, -0.5f, 1.0f, 1.0f,
		 0.5f, -0.5f,  0.5f, 1.0f, 0.0f,
		 0.5f, -0.5f,  0.5f, 1.0f, 0.0f,
		-0.5f, -0.5f,  0.5f, 0.0f, 0.0f,
		-0.5f, -0.5f, -0.5f, 0.0f, 1.0f,
		-0.5f,  0.5f, -0.5f, 0.0f, 1.0f,
		 0.5f,  0.5f, -0.5f, 1.0f, 1.0f,
		 0.5f,  0.5f,  0.5f, 1.0f, 0.0f,
		 0.5f,  0.5f,  0.5f, 1.0f, 0.0f,
		-0.5f,  0.5f,  0.5f, 0.0f, 0.0f,
		-0.5f,  0.5f, -0.5f, 0.0f, 1.0f
	};

	glm::vec3 cube_positions[] = {
		glm::vec3( 0.0f,  0.0f,  0.0f ),
		glm::vec3( 2.0f,  5.0f, -15.0f),
		glm::vec3(-1.5f, -2.2f, -2.5f ),
		glm::vec3(-3.8f, -2.0f, -12.3f),
		glm::vec3( 2.4f, -0.4f, -3.5f ),
		glm::vec3(-1.7f,  3.0f, -7.5f ),
		glm::vec3( 1.3f, -2.0f, -2.5f ),
		glm::vec3( 1.5f,  2.0f, -2.5f ),
		glm::vec3( 1.5f,  0.2f, -1.5f ),
		glm::vec3(-1.3f,  1.0f, -1.5f )
	};

	unsigned int vao, vbo;
	glGenVertexArrays(1, &vao);
	glGenBuffers(1, &vbo);

	glBindVertexArray(vao);

	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5*sizeof(float), 0);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5*sizeof(float), (void *)(3*sizeof(float)));
	glEnableVertexAttribArray(1);

	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	/* load texture */

	int width, height, channels;
	unsigned char *data = stbi_load("container.jpg", &width, &height, &channels, 0);
	if (!data) {
		fprintf(stderr, "failed to load container.jpg\n");
		exit(1);
	}

	unsigned int tex1;
	glGenTextures(1, &tex1);
	glBindTexture(GL_TEXTURE_2D, tex1);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, data);
	glGenerateMipmap(GL_TEXTURE_2D);
	stbi_image_free(data);

	stbi_set_flip_vertically_on_load(true);
	data = stbi_load("awesomeface.png", &width, &height, &channels, 0);
	if (!data) {
		fprintf(stderr, "failed to load awesomeface.png\n");
		exit(1);
	}

	unsigned int tex2;
	glGenTextures(1, &tex2);
	glBindTexture(GL_TEXTURE_2D, tex2);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
	glGenerateMipmap(GL_TEXTURE_2D);
	stbi_image_free(data);

	glBindTexture(GL_TEXTURE_2D, 0);

	/* main loop */

	glUseProgram(shader_program);
	glUniform1i(glGetUniformLocation(shader_program, "tex1"), 0);
	glUniform1i(glGetUniformLocation(shader_program, "tex2"), 1);

	client.last_time = gettime();

	while (!client.closed && wl_display_dispatch_pending(client.wl.display) != -1) {
		float time = gettime();
		client.delta_time = time - client.last_time;
		client.last_time = time;

		glClearColor(0.2f, 0.3f, 0.3f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, tex1);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, tex2);

		glBindVertexArray(vao);

		glm::mat4 view = glm::lookAt(client.camera.pos, client.camera.pos + client.camera.front, client.camera.up);
		glm::mat4 projection = glm::perspective(glm::radians(client.camera.fov), (float)client.width/(float)client.height, 0.1f, 100.0f);
		glUniformMatrix4fv(glGetUniformLocation(shader_program, "view"), 1, GL_FALSE, glm::value_ptr(view));
		glUniformMatrix4fv(glGetUniformLocation(shader_program, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
		for (int i = 0; i < 10; ++i) {
			glm::mat4 model = glm::translate(glm::mat4(1.0f), cube_positions[i]);
			model = glm::rotate(model, glm::radians(i*20.0f), glm::vec3(1.0f, 0.3f, 0.5f));
			glUniformMatrix4fv(glGetUniformLocation(shader_program, "model"), 1, GL_FALSE, glm::value_ptr(model));
			glDrawArrays(GL_TRIANGLES, 0, 36);
		}

		eglSwapBuffers(client.egl.display, client.egl.surface);
	}

	/* cleanup */

	glDeleteVertexArrays(1, &vao);
	glDeleteBuffers(1, &vbo);
	glDeleteTextures(1, &tex1);
	glDeleteTextures(1, &tex2);
	glDeleteProgram(shader_program);

	eglMakeCurrent(client.egl.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(client.egl.display, client.egl.surface);
    wl_egl_window_destroy(client.wl.egl_window);
    eglDestroyContext(client.egl.display, client.egl.context);
	eglTerminate(client.egl.display);

	zwp_relative_pointer_manager_v1_destroy(client.wl.relative_pointer_manager);
	zwp_pointer_constraints_v1_destroy(client.wl.pointer_constraints);
	xdg_toplevel_destroy(client.wl.xdg_toplevel);
	xdg_surface_destroy(client.wl.xdg_surface);
	wl_surface_destroy(client.wl.surface);
	xdg_wm_base_destroy(client.wl.xdg_wm_base);
	wl_compositor_destroy(client.wl.compositor);
	wl_registry_destroy(client.wl.registry);

	wl_display_flush(client.wl.display);
	// TODO: The wl_proxy and wl_event_queue objects need to be manually destroyed by the caller before disconnecting.
	wl_display_disconnect(client.wl.display);

	return 0;
}
