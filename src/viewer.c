#define _POSIX_C_SOURCE 200809L
#include "viewer.h"
#include <SDL.h>
#include <GLES3/gl3.h>
#include <cairo.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

static bool dismiss_on_input;
static bool dismiss_on_mouse;
static Uint64 opened;
static volatile sig_atomic_t stopped;

enum { CELLS, HALO, BACKDROP, ATLAS, HUD_ATLAS, HUD_LINE, TEXTURES };

struct Viewer {
    SDL_Window *window;
    SDL_GLContext context;
    GLuint program;
    GLuint textures[TEXTURES];
    int width, height, cols, rows;
    bool is_fullscreen;
};

static Viewer *active;

static const char vertex[] =
    "#version 300 es\n"
    "void main() {\n"
    "    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);\n"
    "    gl_Position = vec4(p * 2.0 - 1.0, 0, 1);\n"
    "}";

static const char fragment[] =
    "#version 300 es\n"
    "precision highp float; precision highp int;\n"
    "uniform highp sampler2D cells, halo, backdrop, atlas, hudAtlas, hudLine;\n"
    "uniform vec2 canvas, origin, hudOrigin;\n"
    "uniform ivec2 tile, hudTile;\n"
    "uniform vec3 top, deep, hudTint;\n"
    "uniform int hudCount;\n"
    "out vec4 color;\n"
    "float glyph(highp sampler2D sheet, int i, ivec2 size, ivec2 pos) {\n"
    "    return texelFetch(sheet, ivec2(i % 16, i / 16) * size + pos, 0).r;\n"
    "}\n"
    "void main() {\n"
    "    vec2 frag = vec2(gl_FragCoord.x, canvas.y - gl_FragCoord.y);\n"
    "    vec2 uv = frag / canvas, v = uv - vec2(0.5, 0.48);\n"
    "    vec3 col = mix(top, deep, smoothstep(0.0, 0.9, uv.y)) * (1.0 - 0.52 * dot(v, v));\n"
    "    vec2 px = frag - origin, cf = px / vec2(tile);\n"
    "    vec2 guv = cf / vec2(textureSize(cells, 0));\n"
    "    col += texture(backdrop, guv).rgb + 0.42 * texture(halo, guv).rgb;\n"
    "    ivec2 ci = ivec2(floor(cf));\n"
    "    vec4 c = texelFetch(cells, ci, 0);\n"
    "    int i = int(c.a * 255.0 + 0.5);\n"
    "    if (i > 0) col = mix(col, c.rgb, glyph(atlas, i, tile, ivec2(px) - ci * tile));\n"
    "    vec2 hp = frag - hudOrigin;\n"
    "    if (hp.y >= 0.0 && hp.y < float(hudTile.y) && hp.x >= 0.0 && hp.x < float(hudCount * hudTile.x)) {\n"
    "        int k = int(hp.x) / hudTile.x;\n"
    "        int h = int(texelFetch(hudLine, ivec2(k, 0), 0).r * 255.0 + 0.5);\n"
    "        col = mix(col, hudTint, glyph(hudAtlas, h, hudTile, ivec2(hp) - ivec2(k * hudTile.x, 0)));\n"
    "    }\n"
    "    color = vec4(col, 1);\n"
    "}";

static GLint uniform(const char *name) { return glGetUniformLocation(active->program, name); }

static bool compile(GLenum type, const char *source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) {
        glAttachShader(active->program, shader);
    } else {
        char log[2048];
        glGetShaderInfoLog(shader, sizeof log, NULL, log);
        fprintf(stderr, "Shader compilation failed: %s\n", log);
    }
    glDeleteShader(shader);
    return ok;
}

static void stop(int sig) {
    (void)sig;
    stopped = 1;
}

bool viewer_init(bool saver, bool mouse_dismiss) {
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_APP_NAME, "Airport Saver");
    SDL_SetHint("SDL_APP_ID", "airport-saver");
    SDL_SetHint("SDL_VIDEO_WAYLAND_WMCLASS", "airport-saver");
    SDL_SetHint("SDL_VIDEO_X11_WMCLASS", "airport-saver");
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
    dismiss_on_input = saver;
    dismiss_on_mouse = saver && mouse_dismiss;
    SDL_EnableScreenSaver();
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    return true;
}

int viewer_displays(void) { return SDL_GetNumVideoDisplays(); }

const char *viewer_display_name(int index) { return SDL_GetDisplayName(index); }

Viewer *viewer_open(int w, int h, bool fullscreen, int display) {
    active = calloc(1, sizeof *active);
    if (!active) return NULL;
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_RESIZABLE;
    if (fullscreen || dismiss_on_input) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    active->is_fullscreen = fullscreen || dismiss_on_input;
    active->window = SDL_CreateWindow(
        "Airport Saver — Rio de Janeiro",
        SDL_WINDOWPOS_CENTERED_DISPLAY(display),
        SDL_WINDOWPOS_CENTERED_DISPLAY(display),
        w, h, flags
    );
    if (!active->window || !(active->context = SDL_GL_CreateContext(active->window))) goto fail;
    if (fullscreen || dismiss_on_input) SDL_ShowCursor(SDL_DISABLE);
    opened = SDL_GetTicks64();
    SDL_GL_SetSwapInterval(0);
    active->program = glCreateProgram();
    if (!compile(GL_VERTEX_SHADER, vertex) || !compile(GL_FRAGMENT_SHADER, fragment)) goto cleanup;
    glLinkProgram(active->program);
    GLint linked = 0;
    glGetProgramiv(active->program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[2048];
        glGetProgramInfoLog(active->program, sizeof log, NULL, log);
        fprintf(stderr, "Shader link failed: %s\n", log);
        goto cleanup;
    }
    glUseProgram(active->program);
    const char *names[] = {"cells", "halo", "backdrop", "atlas", "hudAtlas", "hudLine"};
    glGenTextures(TEXTURES, active->textures);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (int i = 0; i < TEXTURES; i++) {
        glUniform1i(uniform(names[i]), i);
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, active->textures[i]);
        GLint filter = (i == HALO || i == BACKDROP) ? GL_LINEAR : GL_NEAREST;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 128, 1, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    return active;
fail:
    fprintf(stderr, "SDL: %s\n", SDL_GetError());
cleanup:
    viewer_destroy(active);
    return NULL;
}

bool viewer_select(Viewer *view) {
    active = view;
    return SDL_GL_MakeCurrent(view->window, view->context) == 0;
}

void viewer_toggle_fullscreen(Viewer *view) {
    if (!view || !view->window) return;
    view->is_fullscreen = !view->is_fullscreen;
    SDL_SetWindowFullscreen(view->window, view->is_fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

ViewerAction viewer_next_event(void) {
    if (stopped) return VIEWER_ACT_QUIT;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_DISPLAYEVENT &&
            (e.display.event == SDL_DISPLAYEVENT_CONNECTED ||
             e.display.event == SDL_DISPLAYEVENT_DISCONNECTED)) {
            return VIEWER_ACT_DISPLAYS_CHANGED;
        }
        if (e.type == SDL_QUIT ||
            (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE)) {
            return VIEWER_ACT_QUIT;
        }
        if (e.type == SDL_KEYDOWN) {
            SDL_Keycode sym = e.key.keysym.sym;
            if (sym == SDLK_ESCAPE) return VIEWER_ACT_QUIT;
            if (dismiss_on_input) {
                if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_q) {
                    return VIEWER_ACT_QUIT;
                }
                continue;
            }
            switch (sym) {
                case SDLK_q: return VIEWER_ACT_QUIT;
                case SDLK_1: return VIEWER_ACT_SCENE_RIO;
                case SDLK_2: return VIEWER_ACT_SCENE_TMA;
                case SDLK_3: return VIEWER_ACT_SCENE_GIG;
                case SDLK_4: return VIEWER_ACT_SCENE_SDU;
                case SDLK_PLUS:
                case SDLK_EQUALS:
                case SDLK_KP_PLUS: return VIEWER_ACT_ZOOM_IN;
                case SDLK_MINUS:
                case SDLK_KP_MINUS: return VIEWER_ACT_ZOOM_OUT;
                case SDLK_LEFT:
                case SDLK_a: return VIEWER_ACT_PAN_LEFT;
                case SDLK_RIGHT:
                case SDLK_d: return VIEWER_ACT_PAN_RIGHT;
                case SDLK_UP:
                case SDLK_w: return VIEWER_ACT_PAN_UP;
                case SDLK_DOWN:
                case SDLK_s: return VIEWER_ACT_PAN_DOWN;
                case SDLK_0: return VIEWER_ACT_RESET_CAM;
                case SDLK_r: return VIEWER_ACT_TOGGLE_RADAR;
                case SDLK_l: return VIEWER_ACT_TOGGLE_LABELS;
                case SDLK_t: return VIEWER_ACT_TOGGLE_TRAILS;
                case SDLK_h: return VIEWER_ACT_TOGGLE_HUD;
                case SDLK_f: return VIEWER_ACT_TOGGLE_FULLSCREEN;
                case SDLK_LEFTBRACKET: return VIEWER_ACT_HOUR_PREV;
                case SDLK_RIGHTBRACKET: return VIEWER_ACT_HOUR_NEXT;
                case SDLK_c: return VIEWER_ACT_HOUR_NOW;
                default: break;
            }
        }
        if (dismiss_on_mouse && SDL_GetTicks64() - opened > 1000 &&
            (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEWHEEL ||
             e.type == SDL_FINGERDOWN ||
             (e.type == SDL_MOUSEMOTION && (e.motion.xrel || e.motion.yrel)))) {
            return VIEWER_ACT_QUIT;
        }
    }
    return VIEWER_ACT_NONE;
}

void viewer_size(int *w, int *h) { SDL_GL_GetDrawableSize(active->window, w, h); }

static bool atlas(int texture, int cw) {
    const int ch = 2 * cw;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_A8, 16 * cw, 6 * ch);
    cairo_t *cr = cairo_create(surface);
    cairo_select_font_face(cr, "Liberation Mono", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
    cairo_set_font_options(cr, options);
    cairo_font_options_destroy(options);
    cairo_set_font_size(cr, 100);
    cairo_text_extents_t zero;
    cairo_text_extents(cr, "0", &zero);
    if (zero.x_advance > 0) cairo_set_font_size(cr, 100.0 * cw / zero.x_advance);
    cairo_font_extents_t font;
    cairo_font_extents(cr, &font);
    double baseline = round((ch + font.ascent - font.descent) / 2.0);
    cairo_set_source_rgba(cr, 1, 1, 1, 1);
    for (int i = 1; i < 95; i++) {
        int x = (i % 16) * cw, y = (i / 16) * ch;
        char letter[] = {(char)(32 + i), 0};
        cairo_save(cr);
        cairo_rectangle(cr, x, y, cw, ch);
        cairo_clip(cr);
        cairo_move_to(cr, x, y + baseline);
        cairo_show_text(cr, letter);
        cairo_restore(cr);
    }
    bool ok = cairo_status(cr) == CAIRO_STATUS_SUCCESS;
    if (ok) {
        cairo_surface_flush(surface);
        glActiveTexture(GL_TEXTURE0 + texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 16 * cw, 6 * ch, 0, GL_RED, GL_UNSIGNED_BYTE,
                     cairo_image_surface_get_data(surface));
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return ok;
}

bool viewer_layout(int w, int h, int c, int r, int cw, int bw) {
    active->width = w;
    active->height = h;
    active->cols = c;
    active->rows = r;
    glViewport(0, 0, w, h);
    glUniform2f(uniform("canvas"), (float)w, (float)h);
    glUniform2f(uniform("origin"), roundf((w - c * cw) / 2.f), roundf((h - r * 2 * cw) / 2.f));
    glUniform2i(uniform("tile"), cw, 2 * cw);
    glUniform2i(uniform("hudTile"), bw, 2 * bw);
    glUniform2f(uniform("hudOrigin"),
                roundf((w - ceilf((float)w / bw) * bw) / 2.f) + 4 * bw,
                roundf((h - ceilf((float)h / (2 * bw)) * 2 * bw) / 2.f) + 4 * bw);
    for (int i = CELLS; i <= BACKDROP; i++) {
        glActiveTexture(GL_TEXTURE0 + i);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, c, r, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    }
    return atlas(ATLAS, cw) && atlas(HUD_ATLAS, bw) && glGetError() == GL_NO_ERROR;
}

static bool save_png(const char *path) {
    int width = active->width, height = active->height;
    size_t count = (size_t)width * (size_t)height;
    uint8_t *rgba = malloc(count * 4);
    cairo_surface_t *image = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    bool ok = rgba && cairo_surface_status(image) == CAIRO_STATUS_SUCCESS;
    if (ok) {
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        uint32_t *pixels = (uint32_t *)cairo_image_surface_get_data(image);
        for (int y = 0; y < height; y++) {
            const uint8_t *p = rgba + (size_t)(height - 1 - y) * (size_t)width * 4;
            for (int x = 0; x < width; x++, p += 4)
                pixels[(size_t)y * (size_t)width + (size_t)x] =
                    ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
        }
        cairo_surface_mark_dirty(image);
        ok = cairo_surface_write_to_png(image, path) == CAIRO_STATUS_SUCCESS;
    }
    free(rgba);
    cairo_surface_destroy(image);
    return ok;
}

bool viewer_frame(const uint8_t *cells, const uint8_t *glow, const uint8_t *backdrop,
                  const float *water, const char *hud, const float *tint, const char *snapshot) {
    const uint8_t *buffers[] = {cells, glow, backdrop};
    for (int i = CELLS; i <= BACKDROP; i++) {
        glActiveTexture(GL_TEXTURE0 + i);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, active->cols, active->rows, GL_RGBA, GL_UNSIGNED_BYTE, buffers[i]);
    }
    glUniform3fv(uniform("top"), 1, water);
    glUniform3fv(uniform("deep"), 1, water + 3);
    uint8_t line[160];
    int n = 0;
    while (hud && hud[n] && n < (int)sizeof line) {
        line[n] = (hud[n] > 32 && hud[n] < 127) ? (uint8_t)(hud[n] - 32) : 0;
        n++;
    }
    if (n) {
        glActiveTexture(GL_TEXTURE0 + HUD_LINE);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, n, 1, GL_RED, GL_UNSIGNED_BYTE, line);
        glUniform3fv(uniform("hudTint"), 1, tint);
    }
    glUniform1i(uniform("hudCount"), n);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (snapshot && !save_png(snapshot)) return false;
    if (glGetError() != GL_NO_ERROR) return false;
    SDL_GL_SwapWindow(active->window);
    return true;
}

void viewer_destroy(Viewer *view) {
    if (!view) return;
    if (view->context) SDL_GL_DeleteContext(view->context);
    if (view->window) SDL_DestroyWindow(view->window);
    if (view == active) active = NULL;
    free(view);
}

void viewer_close(void) { SDL_Quit(); }
