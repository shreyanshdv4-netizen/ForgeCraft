#version 100
precision mediump float;

uniform sampler2D uTex;
uniform float uUseTex;

varying vec2 vUV;
varying vec4 vColor;

void main() {
    vec4 c = vColor;
    if (uUseTex > 0.5) {
        vec4 t = texture2D(uTex, vUV);
        c *= t;
    }
    if (c.a < 0.02) discard;
    gl_FragColor = c;
}
