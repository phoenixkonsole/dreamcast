// Sine and cosine for the angles of the game. Those of the library get every angle
// beyond 45 degrees into range with the help of a table of integers, which takes many
// times as long as the rest. GNU GPL v2.
#ifdef __DREAMCAST__

static inline float Quarter(float x, int add) {
    const float turns = x * 0.636619772f;
    int n = static_cast<int>(turns + (turns < 0 ? -0.5f : 0.5f));
    const float k = n;
    // pi/2 in three parts, so that nothing is lost while the product is still exact
    const float f = ((x - k * 1.5703125f) - k * 4.837512969970703125e-4f) - k * 7.54978995489188216e-8f;
    const float f2 = f * f;
    n += add;
    const float s = n & 1 ? 1.0f + f2 * (-0.5f + f2 * (4.1666645683e-2f + f2 * (-1.3887316255e-3f + f2 * 2.4433157118e-5f)))
                          : f + f * f2 * (-1.6666654611e-1f + f2 * (8.3321608736e-3f + f2 * -1.9515295891e-4f));
    return n & 2 ? -s : s;
}

extern "C" {
float sinf(float x) { return Quarter(x, 0); }
float cosf(float x) { return Quarter(x, 1); }
}
#endif
