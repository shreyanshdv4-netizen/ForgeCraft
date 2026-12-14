#version 100
precision mediump float;

uniform sampler2D uAtlas;
uniform float uDaylight;     // 0.16 .. 1.0
uniform vec3 uSkyTint;       // cool blue at night, warm white at day
uniform vec3 uFogColor;
uniform float uFogStart;
uniform float uFogEnd;
uniform float uAlphaCutoff;  // >0 for cutout pass
uniform float uTime;

varying vec2 vLocalUV;
varying float vTile;
varying float vSky;
varying float vBlk;
varying float vShade;
varying float vFogDist;

void main() {
    float tileIdx = floor(vTile + 0.5);
    float col = mod(tileIdx, 16.0);
    float row = floor(tileIdx / 16.0);

    vec2 local = vLocalUV;
    // Gentle animated ripple on water tile (tile 6).
    if (abs(tileIdx - 6.0) < 0.25) {
        local.x += sin(uTime * 1.8 + vLocalUV.y * 3.14159) * 0.04;
        local.y += cos(uTime * 1.5 + vLocalUV.x * 3.14159) * 0.04;
    }

    vec2 cellUV = clamp(fract(local), 0.5 / 16.0, 15.5 / 16.0);
    vec2 uv = (vec2(col, row) + cellUV) / 16.0;

    vec4 tex = texture2D(uAtlas, uv);
    if (tex.a < uAlphaCutoff) discard;

    vec3 skyContrib = uSkyTint * (vSky * uDaylight);
    vec3 blkContrib = vec3(1.0, 0.86, 0.64) * vBlk;
    vec3 light = max(skyContrib, blkContrib);
    light = max(light, vec3(0.075, 0.08, 0.105));

    vec3 litColor = tex.rgb * light * vShade;

    float fogFactor = clamp((vFogDist - uFogStart) / max(1.0, uFogEnd - uFogStart), 0.0, 1.0);
    vec3 finalRgb = mix(litColor, uFogColor, fogFactor * fogFactor);

    gl_FragColor = vec4(finalRgb, tex.a);
}
