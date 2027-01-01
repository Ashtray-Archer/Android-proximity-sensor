/* Keep the actual application text, cache, model, and renderer. Only the
 * hardware availability bit and the Android buffer queue are simulated. */
#include "proximity_model.h"
#include <assert.h>
#include <string.h>
enum { WIDTH = 480, HEIGHT = 900, STRIDE = 487, WINDOW_FORMAT_RGBA_8888 = 1 };
typedef struct { int width, height, stride; void *bits; } ANativeWindow_Buffer;
static uint32_t display_pixels[HEIGHT][STRIDE];
struct android_app { ANativeWindow_Buffer *window; };
struct android_proximity { bool present; };
static bool android_proximity_is_available(const struct android_proximity *sensor)
{
    return sensor->present;
}
static unsigned posts;
static int ANativeWindow_setBuffersGeometry(ANativeWindow_Buffer *window, int x, int y, int mode)
{
    assert(window && !x && !y && mode == WINDOW_FORMAT_RGBA_8888);
    return 0;
}
static int ANativeWindow_lock(ANativeWindow_Buffer *window, ANativeWindow_Buffer *out, void *area)
{
    assert(!area);
    *out = *window;
    return 0;
}
static int ANativeWindow_unlockAndPost(ANativeWindow_Buffer *window)
{
    assert(window->bits == display_pixels);
    ++posts;
    return 0;
}

#define PROXIMITY_DISPLAY_TEST
#include "../app/src/main/c/native_main.c"

#ifdef CHARCOAL_BACKGROUND
#define PAPER 0xff212121U
#define INK 0xfff4f4f4U
#else
#define PAPER 0xff181818U
#define INK 0xffeeeeeeU
#endif

static uint32_t expected_ink(uint32_t color, unsigned coverage)
{
    uint32_t result = 0xff000000U;
    for (unsigned bit = 0; bit < 24; bit += 8) {
        unsigned gray = ((color >> bit) & 255U) * coverage + (PAPER & 255U) * (255U - coverage);
        result |= ((gray + 127U) / 255U) << bit;
    }
    return result;
}

static bool line_matches(int top, const char *label, int scale, uint32_t color)
{
    int left = (WIDTH - (6 * (int)strlen(label) - 1) * scale) / 2;
    for (int i = 0; label[i] != 0; ++i) {
        unsigned char mask[35 * 6 * 6] = {0};
        if (label[i] != ' ') {
            assert(sf57_render_coverage((unsigned char)label[i], (unsigned)scale,
                0.0, 0.0, mask, (size_t)(35 * scale * scale)));
        }
        for (int y = 0; y < 7 * scale; ++y) {
            for (int x = 0; x < 5 * scale; ++x) {
                unsigned coverage = mask[y * 5 * scale + x];
                if (display_pixels[top + y][left + 6 * scale * i + x] != expected_ink(color, coverage))
                    return false;
            }
        }
    }
    return true;
}

static void frame(struct proximity_state *state, const char *name, uint32_t color,
                  const char *value, const char *high)
{
    clear_glyph_mask_cache();
    for (int pass = 0; pass < 2; ++pass) {
        unsigned before = posts;
        memset(display_pixels, 0xa5, sizeof(display_pixels));
        draw_screen(state);
        assert(posts == before + 1 && display_pixels[0][0] == PAPER);
        assert(line_matches(279, name, 6, color));
        assert(line_matches(549, value, 6, INK));
        assert(line_matches(720, high, 4, INK));
        for (int y = 0; y < HEIGHT; ++y)
            assert(display_pixels[y][WIDTH] == 0xa5a5a5a5U);
    }
}

int main(void)
{
    ANativeWindow_Buffer window = {WIDTH, HEIGHT, STRIDE, display_pixels};
    struct android_app app = {&window};
    struct proximity_state state = {.app = &app};
    proximity_model_initialize(&state.model);
    frame(&state, "NO SENSOR", INK, "--", "--");
    state.android_sensor.present = true;
    frame(&state, "WAIT", INK, "--", "--");
    assert(proximity_model_accept(&state.model, 1, 5.0F) == PROXIMITY_ACCEPTED);
    frame(&state, "WAIT", INK, "5.00 cm", "5.00 cm");
    float below = nextafterf(5.0F, 0.0F);
    float above = nextafterf(5.0F, 6.0F);
    const float samples[] = {below, 5.0F, below, 5.0F, above, 5.0F, above};
    const bool is_near[] = {true, false, true, false, false, true, false};
    for (int index = 0; index < 7; ++index) {
        assert(proximity_model_accept(&state.model, 2 + index, samples[index]) == PROXIMITY_ACCEPTED);
        assert(state.model.maximum_observed_cm == (index < 4 ? 5.0F : above));
        assert(state.model.near == is_near[index]);
        frame(&state, is_near[index] ? "NEAR" : "FAR",
              is_near[index] ? 0xff40c0ffU : 0xff80d0a0U, "5.00 cm", "5.00 cm");
        assert(!line_matches(549, "6.00 cm", 6, INK));
    }
    assert(proximity_model_accept(&state.model, 10, 2.25F) == PROXIMITY_ACCEPTED);
    frame(&state, "NEAR", 0xff40c0ffU, "2.25 cm", "5.00 cm");
    clear_glyph_mask_cache();
    puts("PASS 22 cold/warm native frames, adjacent floats, moving maximum, absent sensor and units");
    return 0;
}
