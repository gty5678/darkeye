bool outsideCoverage(float opacity)
{
    // Use the same screen-door coverage for solid, transmissive and auxiliary
    // passes so a fading model keeps its normal depth ordering.
    vec2 pixel=floor(gl_FragCoord.xy);
    float threshold=fract(52.9829189*fract(dot(pixel,vec2(0.06711056,0.00583715))));
    return opacity<1.0 && opacity<=threshold;
}
