#version 100
precision mediump float;

uniform sampler2D uTex;
uniform float uUseTex;     // 1.0 = sample texture, 0.0 = vertex color only
uniform vec4 uFlashColor;  // rgb=flash color, a=blend weight (hurt red / blaster white)

varying vec2 vUV;
varying vec4 vColor;

void main() {
    vec4 base = vColor;
    if (uUseTex > 0.5) {
        vec4 t = texture2D(uTex, vUV);
        if (t.a < 0.08) discard;
        base *= t;
    }
    vec3 rgb = mix(base.rgb, uFlashColor.rgb, uFlashColor.a);
    gl_FragColor = vec4(rgb, base.a);
}
