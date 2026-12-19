#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wayland-client.h>
#include <wayland-egl.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>

#include "xdg-shell.h"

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
static PFNGLDELETESHADERPROC            glDeleteShader;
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
static PFNGLUNIFORM1IPROC               glUniform1i;
static PFNGLUSEPROGRAMPROC              glUseProgram;
static PFNGLVERTEXATTRIBPOINTERPROC     glVertexAttribPointer;
static PFNGLVIEWPORTPROC                glViewport;

typedef struct {
	struct {
		struct wl_display    *display;
		struct wl_registry   *registry;
		struct wl_compositor *compositor;
		struct wl_surface    *surface;
		struct xdg_wm_base   *xdg_wm_base;
		struct xdg_surface   *xdg_surface;
		struct xdg_toplevel  *xdg_toplevel;
		struct wl_egl_window *egl_window;
	} wl;
	struct {
		EGLDisplay display;
		EGLConfig  config;
		EGLContext context;
		EGLSurface surface;
	} egl;

	bool running;
	int width, height;
	int pending_width, pending_height;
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
	client->running = false;
}

static void
xdg_toplevel_configure_bounds(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height)
{
}

static void
xdg_toplevel_wm_capabilities(void *data, struct xdg_toplevel *toplevel, struct wl_array *capabilities)
{
}

static const struct xdg_toplevel_listener
xdg_toplevel_listener = {
	.configure        = xdg_toplevel_configure,
	.close            = xdg_toplevel_close,
	.configure_bounds = xdg_toplevel_configure_bounds,
	.wm_capabilities  = xdg_toplevel_wm_capabilities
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
registry_global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
	Client *client = (Client *)data;
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		client->wl.compositor = (struct wl_compositor *)wl_registry_bind(registry, name, &wl_compositor_interface, 1);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		client->wl.xdg_wm_base = (struct xdg_wm_base *)wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
		xdg_wm_base_add_listener(client->wl.xdg_wm_base, &xdg_wm_base_listener, 0);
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

int
main(void)
{
	Client client = {};
	client.width  = client.pending_width  = 800;
	client.height = client.pending_height = 600;

	/* wayland */

	client.wl.display = wl_display_connect(0);
	if (!client.wl.display) {
		fprintf(stderr, "wl_display_connect\n");
		exit(1);
	}

	client.wl.registry = wl_display_get_registry(client.wl.display);
	wl_registry_add_listener(client.wl.registry, &registry_listener, &client);

	wl_display_roundtrip(client.wl.display);

	if (!client.wl.compositor || !client.wl.xdg_wm_base) {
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
	glDeleteShader            = (PFNGLDELETESHADERPROC)eglGetProcAddress("glDeleteShader");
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
	glUniform1i               = (PFNGLUNIFORM1IPROC)eglGetProcAddress("glUniform1i");
	glUseProgram              = (PFNGLUSEPROGRAMPROC)eglGetProcAddress("glUseProgram");
	glVertexAttribPointer     = (PFNGLVERTEXATTRIBPOINTERPROC)eglGetProcAddress("glVertexAttribPointer");
	glViewport                = (PFNGLVIEWPORTPROC)eglGetProcAddress("glViewport");

	/* main loop */

	glViewport(0, 0, client.width, client.height);

	client.running = true;
	while (client.running && wl_display_dispatch_pending(client.wl.display) != -1) {
		// glClearColor(0.2f, 0.3f, 0.3f, 1.0f);
		// glClear(GL_COLOR_BUFFER_BIT);
		eglSwapBuffers(client.egl.display, client.egl.surface);
	}

	/* cleanup */

	eglMakeCurrent(client.egl.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(client.egl.display, client.egl.surface);
    wl_egl_window_destroy(client.wl.egl_window);
    eglDestroyContext(client.egl.display, client.egl.context);
	eglTerminate(client.egl.display);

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
