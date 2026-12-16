// Same output transform and nearest-code decision as frame/composite_common.slang.
uint code(float x) {
    float a = saturate(x);
    float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return uint(floor(e * 255.0 + 0.5));
}
