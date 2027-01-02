// faces.cpp: see faces.h. The same as tools/get_pictures.py does, for the Android app.
#include "faces.h"
#include "../third_party/facedetect/facedetectcnn.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <vector>

// Where the face goes, as a share of the photo's width, measured from the league's own good headshots.
static const float EYES_APART = 0.193f, EYE_TO_MOUTH = 0.178f, EYES_X = 0.5f, EYES_Y = 0.385f;
static const float SHARP = 18;      // eyes this many dots apart are enough for the game's 48 x 48

struct Image { int w, h; std::vector<uint8_t> rgb; };
struct Face { float x, y, scale, tilt, sure, away; };       // the point between the eyes, and how much bigger it is than it should be

static Image shrink(const Image &in, int w, int h)
{
    Image out { w, h, std::vector<uint8_t>((size_t)w * h * 3) };
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        int x0 = (int)((int64_t)x * in.w / w), x1 = std::max(x0 + 1, (int)((int64_t)(x + 1) * in.w / w)), y0 = (int)((int64_t)y * in.h / h), y1 = std::max(y0 + 1, (int)((int64_t)(y + 1) * in.h / h));
        unsigned sum[3] = { 0, 0, 0 }, n = (unsigned)(x1 - x0) * (unsigned)(y1 - y0);
        for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) for (int k = 0; k < 3; k++) sum[k] += in.rgb[((size_t)j * in.w + i) * 3 + k];
        for (int k = 0; k < 3; k++) out.rgb[((size_t)y * w + x) * 3 + k] = (uint8_t)(sum[k] / n);
    }
    return out;
}

static bool find_face(const Image &im, Face *f)
{
    const int MOST = 640; float by = 1; const Image *use = &im; Image small;
    if (std::max(im.w, im.h) > MOST) { by = (float)std::max(im.w, im.h) / MOST; small = shrink(im, std::max(1, (int)(im.w / by)), std::max(1, (int)(im.h / by))); use = &small; }
    std::vector<uint8_t> bgr(use->rgb); for (size_t i = 0; i < bgr.size(); i += 3) std::swap(bgr[i], bgr[i + 2]);
    std::unique_ptr<int[]> room(new int[FACEDETECTION_RESULT_BUFFER_SIZE / sizeof(int) + 1]);
    { static std::once_flag ready; std::call_once(ready, [] {       // the first call sets the library up, which mustn't happen twice at once
        std::vector<uint8_t> gray(64 * 64 * 3, 128); std::unique_ptr<int[]> r(new int[FACEDETECTION_RESULT_BUFFER_SIZE / sizeof(int) + 1]); facedetect_cnn((unsigned char *)r.get(), gray.data(), 64, 64, 64 * 3); }); }
    const int *found = facedetect_cnn((unsigned char *)room.get(), bgr.data(), use->w, use->h, use->w * 3);
    const short *best = nullptr; float most = 0;
    for (int i = 0; found && i < *found; i++) {
        const short *q = (const short *)(found + 1) + 16 * i; float size = (float)q[3] * q[4] * q[0];       // people in the background are smaller
        if (q[0] >= 70 && size > most) { most = size; best = q; }
    }
    if (!best) return false;
    float p[10]; for (int i = 0; i < 10; i++) p[i] = ((float)best[5 + i] + 0.5f) * by;
    float ex = (p[0] + p[2]) / 2, ey = (p[1] + p[3]) / 2, mx = (p[6] + p[8]) / 2, my = (p[7] + p[9]) / 2, apart = std::hypot(p[2] - p[0], p[3] - p[1]), down = std::hypot(mx - ex, my - ey);
    // Eyes look closer together when she looks away, and the mouth looks nearer when she looks up or down. The longer one is true.
    *f = Face { ex, ey, std::max(apart / EYES_APART, down / EYE_TO_MOUTH) / FACE_SIZE, std::atan2(p[3] - p[1], p[2] - p[0]), (float)best[0] / 100, std::fabs(p[4] - ex) / std::max(apart, 1.0f) };
    return f->scale > 0;
}

// Her head and shoulders, size x size. Past the picture's edge, a plain light backdrop goes on, and anything else is mirrored.
static Image crop(const Image &im, const Face &f, int size, bool plain, const uint8_t back[3])
{
    Image out { size, size, std::vector<uint8_t>((size_t)size * size * 3) };
    float k = f.scale * FACE_SIZE / (float)size, c = std::cos(f.tilt) * k, s = std::sin(f.tilt) * k; int n = std::min(8, std::max(1, (int)std::ceil(k * 1.2f)));
    auto mirror = [](int v, int most) { int period = std::max(1, 2 * (most - 1)); v = ((v % period) + period) % period; return v < most ? v : period - v; };
    for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) {
        float sum[3] = { 0, 0, 0 };
        for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
            float dx = (float)x + ((float)i + 0.5f) / (float)n - EYES_X * (float)size, dy = (float)y + ((float)j + 0.5f) / (float)n - EYES_Y * (float)size;
            float X = f.x + c * dx - s * dy - 0.5f, Y = f.y + s * dx + c * dy - 0.5f; int x0 = (int)std::floor(X), y0 = (int)std::floor(Y); float fx = X - (float)x0, fy = Y - (float)y0;
            for (int q = 0; q < 4; q++) {
                int u = x0 + (q & 1), v = y0 + (q >> 1); float part = (q & 1 ? fx : 1 - fx) * (q >> 1 ? fy : 1 - fy); const uint8_t *from = back;
                if (!plain || (u >= 0 && u < im.w && v >= 0 && v < im.h)) from = &im.rgb[((size_t)mirror(v, im.h) * im.w + mirror(u, im.w)) * 3];
                for (int z = 0; z < 3; z++) sum[z] += part * from[z];
            }
        }
        for (int z = 0; z < 3; z++) out.rgb[((size_t)y * size + x) * 3 + z] = (uint8_t)std::min(255.0f, sum[z] / (float)(n * n) + 0.5f);
    }
    return out;
}

static bool light_backdrop(const Image &im, uint8_t back[3])
{
    int rows = std::max(2, im.h / 40); rows = std::min(rows, im.h); size_t n = (size_t)rows * im.w, near = 0;
    for (int k = 0; k < 3; k++) { std::vector<uint8_t> v(n); for (size_t i = 0; i < n; i++) v[i] = im.rgb[i * 3 + k]; std::nth_element(v.begin(), v.begin() + (long)(n / 2), v.end()); back[k] = v[n / 2]; }
    for (size_t i = 0; i < n; i++) { int off = 0; for (int k = 0; k < 3; k++) off = std::max(off, std::abs(im.rgb[i * 3 + k] - back[k])); near += off < 40; }
    return std::min({ back[0], back[1], back[2] }) > 180 && near * 10 > n * 6;
}

int face_fit(const uint32_t *pixels, int w, int h, uint32_t *out)
{
    if (w < 24 || h < 24 || w > 8192 || h > 8192) return FACE_NONE;
    Image im { w, h, std::vector<uint8_t>((size_t)w * h * 3) };
    for (size_t i = 0; i < (size_t)w * h; i++) { uint32_t p = pixels[i], a = p >> 24; for (int k = 0; k < 3; k++) im.rgb[i * 3 + k] = (uint8_t)(((p >> (16 - 8 * k) & 255) * a + 255 * (255 - a) + 127) / 255); }      // white behind a cut-out
    Face f, again; uint8_t back[3];
    if (!find_face(im, &f)) return FACE_NONE;
    bool plain = light_backdrop(im, back), good = f.scale * FACE_SIZE * EYES_APART >= SHARP && f.sure > 0.8f && f.away < 0.45f;
    if (std::fabs(f.tilt) < 0.105f) f.tilt = 0;         // a slight tilt is her own
    // Measure again at the same size as all the others, twice as large as needed, because the finder works in whole dots.
    Image look = crop(im, f, FACE_SIZE * 2, plain, back);
    if (find_face(look, &again)) {
        float seen = again.scale / 2;
        if (seen > 0.7f && seen < 1.4f) {
            float k = f.scale / 2, dx = again.x - EYES_X * FACE_SIZE * 2, dy = again.y - EYES_Y * FACE_SIZE * 2;
            f.x += k * (std::cos(f.tilt) * dx - std::sin(f.tilt) * dy); f.y += k * (std::sin(f.tilt) * dx + std::cos(f.tilt) * dy); f.scale *= seen;
        }
    }
    Image done = crop(im, f, FACE_SIZE, plain, back);
    for (size_t i = 0; i < (size_t)FACE_SIZE * FACE_SIZE; i++) out[i] = 0xFF000000u | (uint32_t)done.rgb[i * 3] << 16 | (uint32_t)done.rgb[i * 3 + 1] << 8 | done.rgb[i * 3 + 2];
    return good ? FACE_GOOD : FACE_POOR;
}

#ifdef __ANDROID__
#include <jni.h>
extern "C" JNIEXPORT jint JNICALL Java_io_github_wylew_nhl94_Pictures_fit(JNIEnv *env, jclass, jintArray pixels, jint w, jint h, jintArray out)
{
    if (w < 1 || h < 1 || env->GetArrayLength(pixels) < (jlong)w * h || env->GetArrayLength(out) < FACE_SIZE * FACE_SIZE) return FACE_NONE;
    std::vector<uint32_t> in((size_t)w * h), done((size_t)FACE_SIZE * FACE_SIZE);
    env->GetIntArrayRegion(pixels, 0, w * h, (jint *)in.data());
    int r = face_fit(in.data(), w, h, done.data());
    if (r != FACE_NONE) env->SetIntArrayRegion(out, 0, FACE_SIZE * FACE_SIZE, (const jint *)done.data());
    return r;
}
#endif
