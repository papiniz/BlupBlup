// BlupBlup hero: ocean bubbles -> instant freeze -> scroll cracks -> shatter.
window.__heroOk = true;
// Build:  npx esbuild tools/hero3d/hero.src.js --bundle --minify --format=iife --outfile=docs/js/hero.js
import {
  WebGLRenderer, Scene, PerspectiveCamera, Group, Mesh, IcosahedronGeometry, SphereGeometry,
  PlaneGeometry, ShaderMaterial, InstancedBufferGeometry, InstancedBufferAttribute,
  BufferAttribute, Vector2, Vector3, Color, AdditiveBlending, DoubleSide, FrontSide
} from "three";

const root = document.documentElement;
const pin = document.getElementById("top");
const canvas = document.getElementById("heroCanvas");
const reduced = window.matchMedia("(prefers-reduced-motion: reduce)").matches;

const T_FREEZE = 3.3;      // seconds after start when everything turns to ice
const T_FREEZE_LEN = 0.55; // sweep duration
const T_TEXT = T_FREEZE + 0.35;
const WATER_Y = -0.8;

const clamp = (v, a = 0, b = 1) => Math.min(b, Math.max(a, v));
const smooth = (a, b, v) => { const t = clamp((v - a) / (b - a)); return t * t * (3 - 2 * t); };
const easeOut3 = (t) => 1 - Math.pow(1 - t, 3);
const easeOut5 = (t) => 1 - Math.pow(1 - t, 5);

function revealText() {
  root.classList.add("hero-ready");
}
setTimeout(revealText, 9000); // safety net

let renderer;
try {
  renderer = new WebGLRenderer({ canvas, antialias: true, alpha: true, powerPreference: "high-performance" });
} catch (e) {
  renderer = null;
}

if (!renderer || !canvas) {
  root.classList.add("no-webgl", "hero-ready");
} else {
  init();
}

function init() {
  renderer.setClearColor(0x000000, 0);
  const scene = new Scene();
  const camera = new PerspectiveCamera(38, 1, 0.1, 140);
  const camBase = new Vector3(0, 0.6, 10);
  const camTarget = new Vector3(0, 2.0, 0);

  const GLSL_NOISE = /* glsl */`
    float h13(vec3 p){ p = fract(p*0.1031); p += dot(p, p.zyx+31.32); return fract((p.x+p.y)*p.z); }
    vec3 h33(vec3 p){
      p = fract(p*vec3(.1031,.1030,.0973)); p += dot(p, p.yxz+33.33);
      return fract((p.xxy+p.yxx)*p.zyx);
    }
    float vnoise(vec3 p){
      vec3 i = floor(p), f = fract(p); f = f*f*(3.-2.*f);
      float a = mix(mix(h13(i),h13(i+vec3(1,0,0)),f.x), mix(h13(i+vec3(0,1,0)),h13(i+vec3(1,1,0)),f.x), f.y);
      float b = mix(mix(h13(i+vec3(0,0,1)),h13(i+vec3(1,0,1)),f.x), mix(h13(i+vec3(0,1,1)),h13(i+vec3(1,1,1)),f.x), f.y);
      return mix(a,b,f.z);
    }
    float fbm(vec3 p){ float s=0., a=.5; for(int i=0;i<4;i++){ s+=a*vnoise(p); p*=2.03; a*=.5; } return s; }
    // returns (F1, F2) distances to nearest feature points
    vec2 voro3(vec3 x){
      vec3 p = floor(x), f = fract(x); vec2 r = vec2(8.);
      for(int k=-1;k<=1;k++) for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++){
        vec3 g = vec3(float(i),float(j),float(k));
        vec3 o = h33(p+g);
        float d = length(g + o - f);
        if(d<r.x){ r.y=r.x; r.x=d; } else if(d<r.y){ r.y=d; }
      }
      return r;
    }
  `;

  /* ---------------------------------------------------------------- hero bubble */
  const heroGeo = new IcosahedronGeometry(1, 3).toNonIndexed();
  {
    const pos = heroGeo.attributes.position;
    const n = pos.count / 3;
    const center = new Float32Array(pos.count * 3);
    const faceN = new Float32Array(pos.count * 3);
    const rnd = new Float32Array(pos.count * 3);
    const a = new Vector3(), b = new Vector3(), c = new Vector3(), m = new Vector3(), fn = new Vector3();
    for (let f = 0; f < n; f++) {
      a.fromBufferAttribute(pos, f * 3); b.fromBufferAttribute(pos, f * 3 + 1); c.fromBufferAttribute(pos, f * 3 + 2);
      m.copy(a).add(b).add(c).multiplyScalar(1 / 3);
      fn.copy(b).sub(a).cross(c.clone().sub(a)).normalize();
      if (fn.dot(m) < 0) fn.negate();
      const r0 = Math.random(), r1 = Math.random(), r2 = Math.random();
      for (let v = 0; v < 3; v++) {
        const i = (f * 3 + v) * 3;
        center[i] = m.x; center[i + 1] = m.y; center[i + 2] = m.z;
        faceN[i] = fn.x; faceN[i + 1] = fn.y; faceN[i + 2] = fn.z;
        rnd[i] = r0; rnd[i + 1] = r1; rnd[i + 2] = r2;
      }
    }
    heroGeo.setAttribute("aCenter", new BufferAttribute(center, 3));
    heroGeo.setAttribute("aFaceN", new BufferAttribute(faceN, 3));
    heroGeo.setAttribute("aRand", new BufferAttribute(rnd, 3));
  }

  const heroMat = new ShaderMaterial({
    transparent: true,
    side: FrontSide,
    depthWrite: true,
    uniforms: {
      uTime: { value: 0 }, uFreeze: { value: 0 }, uFlash: { value: 0 },
      uCrack: { value: 0 }, uShatter: { value: 0 },
      uImpact: { value: new Vector3(-0.28, 0.12, 0.95).normalize() }
    },
    vertexShader: /* glsl */`
      attribute vec3 aCenter; attribute vec3 aFaceN; attribute vec3 aRand;
      uniform float uShatter;
      varying vec3 vN; varying vec3 vObj; varying vec3 vW; varying float vFade; varying vec3 vFaceRand;
      mat3 rotAxis(vec3 ax, float an){
        ax = normalize(ax); float s = sin(an), c = cos(an), t = 1.-c;
        return mat3(t*ax.x*ax.x+c, t*ax.x*ax.y+s*ax.z, t*ax.x*ax.z-s*ax.y,
                    t*ax.x*ax.y-s*ax.z, t*ax.y*ax.y+c, t*ax.y*ax.z+s*ax.x,
                    t*ax.x*ax.z+s*ax.y, t*ax.y*ax.z-s*ax.x, t*ax.z*ax.z+c);
      }
      void main(){
        float s = uShatter;
        float delay = aRand.x*0.28;
        float k = clamp((s-delay)/(1.0-delay), 0., 1.);
        float e = 1. - pow(1.-k, 3.);
        vec3 dir = normalize(aCenter*1.2 + (aRand-0.5)*1.1 + vec3(0.,0.15,0.35));
        vec3 local = position - aCenter;
        local = rotAxis(aRand*2.-1., k*(2.0+aRand.y*7.)) * local;
        float shrink = 1.0 - 0.35*smoothstep(0.55,1.,k);
        float dist = (1.6 + aRand.y*5.2) * e;
        vec3 p = aCenter + local*shrink + dir*dist;
        p.y -= k*k*(1.2+aRand.z*1.6);
        p.z += e*2.6*aRand.z;       // a lot of it flies toward the viewer
        vec3 smoothN = normalize(position);
        vec3 n = normalize(mix(smoothN, aFaceN, smoothstep(0., .02, s)));
        vN = normalMatrix * n;
        vObj = position;
        vFaceRand = aRand;
        vFade = 1. - smoothstep(0.62, 1.0, k);
        vec4 wp = modelMatrix * vec4(p, 1.);
        vW = wp.xyz;
        gl_Position = projectionMatrix * viewMatrix * wp;
      }
    `,
    fragmentShader: /* glsl */`
      uniform float uTime, uFreeze, uFlash, uCrack, uShatter; uniform vec3 uImpact;
      varying vec3 vN; varying vec3 vObj; varying vec3 vW; varying float vFade; varying vec3 vFaceRand;
      ${GLSL_NOISE}
      void main(){
        vec3 N = normalize(vN); vec3 V = normalize(cameraPosition - vW);
        if(!gl_FrontFacing) N = -N;
        float ndv = clamp(dot(N,V), 0., 1.);
        float fres = pow(1.-ndv, 3.);
        vec3 L = normalize(vec3(-.55,.8,.7));
        vec3 H = normalize(L+V);

        // --- liquid bubble look (before freeze)
        vec3 film = .5+.5*cos(6.2831*(vec3(0.,.33,.67) + ndv*1.1 + uTime*.04 + vObj.y*.25));
        vec3 bubbleC = mix(vec3(.45,.78,1.), film, .65);
        float bubbleA = .05 + fres*.7;
        float spec = pow(max(dot(N,H),0.), 90.);
        bubbleC += spec*1.2;
        bubbleA += spec*.8;

        // --- ice look (after freeze)
        float fr = fbm(vObj*5.5);
        float fr2 = fbm(vObj*14.+3.);
        vec3 deep = vec3(.03,.22,.52);
        vec3 shallow = vec3(.62,.86,1.);
        vec3 iceC = mix(deep, shallow, smoothstep(.0,.95, 1.-ndv + fr*.45));
        iceC = mix(iceC, vec3(.93,.985,1.), smoothstep(.55,.9,fr2)*.55);
        iceC += pow(max(dot(N,H),0.), 36.)*1.1;
        iceC += fres*vec3(.35,.7,1.)*.9;
        float iceA = .58 + fres*.38 + smoothstep(.5,.9,fr2)*.12;

        // freeze sweeps from bottom to top
        float t = vObj.y*.5+.5;
        float fz = smoothstep(0., .22, uFreeze*1.35 - t*.35);
        vec3 col = mix(bubbleC, iceC, fz);
        float a = mix(bubbleA, iceA, fz);
        // frost front glow
        float front = smoothstep(0.,.1,uFreeze*1.35 - t*.35) * (1.-smoothstep(.1,.3,uFreeze*1.35 - t*.35));
        col += front*vec3(.8,.95,1.)*1.2;
        col += uFlash*vec3(.55,.8,1.)*(.4+fres);

        // --- cracks: voronoi edges radiating from the impact point
        vec3 on = normalize(vObj);
        float dI = distance(on, uImpact) + (fbm(on*4.)-.5)*.45;
        float reach = uCrack*2.2;
        float inReach = 1. - smoothstep(reach-.18, reach, dI);
        vec2 v1 = voro3(on*2.6 + 7.);
        vec2 v2 = voro3(on*5.8 + 1.);
        float e1 = v1.y - v1.x, e2 = v2.y - v2.x;
        float w1 = .03 + .05*(1.-uCrack);
        float line1 = (1.-smoothstep(0., w1, e1)) * inReach;
        float line2 = (1.-smoothstep(0., w1*.7, e2)) * (1.-smoothstep(reach*.45, reach*.8, dI)) * step(.25,uCrack);
        float crack = clamp(line1+line2*.8, 0., 1.) * step(.001,uCrack) * fz;
        // whitened stress zone around cracks
        float stress = inReach * smoothstep(.0,.5,uCrack) * .22 * fz;
        col = mix(col, vec3(.9,.97,1.), stress);
        col = mix(col, vec3(.97,1.,1.), crack);
        col += crack*vec3(.4,.8,1.)*.9;
        a = max(a, crack*.98);

        // shards: brighter, crisp edges
        float sh = smoothstep(0.,.05,uShatter);
        col += sh*(pow(1.-ndv,2.)*vec3(.5,.85,1.)*.9 + vFaceRand.x*.12);
        a = mix(a, max(a,.78), sh);

        a *= vFade;
        gl_FragColor = vec4(col, clamp(a,0.,1.));
      }
    `
  });
  const heroMesh = new Mesh(heroGeo, heroMat);

  /* ---------------------------------------------------------------- small bubbles */
  const BUBBLE_COUNT = 46;
  const baseSphere = new SphereGeometry(1, 22, 16);
  const bGeo = new InstancedBufferGeometry();
  bGeo.index = baseSphere.index;
  bGeo.setAttribute("position", baseSphere.attributes.position);
  bGeo.setAttribute("normal", baseSphere.attributes.normal);
  {
    const a1 = new Float32Array(BUBBLE_COUNT * 4); // x, z, speed, delay
    const a2 = new Float32Array(BUBBLE_COUNT * 4); // size, phase, sway, rand
    for (let i = 0; i < BUBBLE_COUNT; i++) {
      const near = Math.random() < .5;
      a1[i * 4] = (Math.random() * 2 - 1) * 4.6;
      a1[i * 4 + 1] = -3.5 + Math.random() * 6.2;
      a1[i * 4 + 2] = .12 + Math.random() * .14;
      a1[i * 4 + 3] = Math.random() * 1.8;
      const big = Math.random() < .18;
      a2[i * 4] = big ? .28 + Math.random() * .22 : .07 + Math.random() * .17;
      a2[i * 4 + 1] = Math.random() * 6.28;
      a2[i * 4 + 2] = .5 + Math.random() * .9;
      a2[i * 4 + 3] = Math.random();
    }
    bGeo.setAttribute("aA", new InstancedBufferAttribute(a1, 4));
    bGeo.setAttribute("aB", new InstancedBufferAttribute(a2, 4));
    bGeo.instanceCount = BUBBLE_COUNT;
  }
  const bubbleMat = new ShaderMaterial({
    transparent: true, depthWrite: false,
    uniforms: { uBT: { value: 0 }, uTime: { value: 0 }, uFreeze: { value: 0 }, uShatter: { value: 0 }, uFlash: { value: 0 }, uH: { value: 6.2 }, uSpread: { value: 3 }, uSize: { value: 1 }, uWaterY: { value: WATER_Y } },
    vertexShader: /* glsl */`
      attribute vec4 aA; attribute vec4 aB;
      uniform float uBT, uShatter, uH, uWaterY, uSpread, uSize;
      varying vec3 vN; varying vec3 vW; varying float vA; varying float vY; varying float vR;
      void main(){
        float f = clamp((uBT - aA.w)*aA.z, 0., 1.);
        float grow = smoothstep(0., .06, f) * (1. - smoothstep(.985, 1., f));
        float size = aB.x * grow * uSize;
        vec3 c = vec3(aA.x/4.6*uSpread, uWaterY + f*uH, aA.y);
        c.x += sin(uBT*aB.z + aB.y)*.18*f;
        c.z += cos(uBT*aB.z*.8 + aB.y)*.12*f;
        // wobble squash while liquid
        vec3 p = position;
        float wob = 1.+sin(uBT*7.+aB.y)*.04;
        p.y *= wob; p.x /= wob;
        // shatter: pop outward and vanish
        float k = clamp((uShatter - aB.w*.3)/(.7), 0., 1.);
        vec3 dir = normalize(vec3(aA.x - 0., f*uH - 1.5, aA.y + 2.) + .001);
        c += dir * (1.-pow(1.-k,3.)) * (3. + aB.x*10.);
        size *= 1. - smoothstep(.15,.8,k);
        vec4 wp = modelMatrix * vec4(c + p*size, 1.);
        vW = wp.xyz; vN = normalize(mat3(modelMatrix)*normal);
        vA = 1.; vY = f; vR = aB.w;
        gl_Position = projectionMatrix * viewMatrix * wp;
      }
    `,
    fragmentShader: /* glsl */`
      uniform float uTime, uFreeze, uFlash;
      varying vec3 vN; varying vec3 vW; varying float vA; varying float vY; varying float vR;
      ${GLSL_NOISE}
      void main(){
        vec3 N = normalize(vN); vec3 V = normalize(cameraPosition - vW);
        float ndv = clamp(dot(N,V),0.,1.);
        float fres = pow(1.-ndv,3.);
        vec3 L = normalize(vec3(-.55,.8,.7)); vec3 H = normalize(L+V);
        vec3 film = .5+.5*cos(6.2831*(vec3(0.,.33,.67) + ndv*1.3 + vR));
        vec3 bc = mix(vec3(.5,.8,1.), film, .7);
        float ba = .04 + fres*.75;
        float sp = pow(max(dot(N,H),0.),80.);
        bc += sp*1.3; ba += sp*.7;
        float fr = vnoise(N*7.+vR*10.);
        vec3 ic = mix(vec3(.12,.4,.78), vec3(.82,.95,1.), smoothstep(0.,1.,1.-ndv+fr*.4));
        ic += pow(max(dot(N,H),0.),30.)*.9 + fres*vec3(.3,.65,1.)*.8;
        float ia = .55 + fres*.4;
        float fz = smoothstep(0.,.2, uFreeze*1.35 - clamp((vW.y+1.)/7.,0.,1.)*.35);
        vec3 col = mix(bc, ic, fz) + uFlash*vec3(.5,.8,1.)*(.3+fres);
        float a = mix(ba, ia, fz);
        gl_FragColor = vec4(col, clamp(a,0.,1.));
      }
    `
  });
  const bubbles = new Mesh(bGeo, bubbleMat);
  bubbles.frustumCulled = false;

  /* ---------------------------------------------------------------- ocean */
  const waterGeo = new PlaneGeometry(160, 90, 220, 120);
  waterGeo.rotateX(-Math.PI / 2);
  const waterMat = new ShaderMaterial({
    transparent: false,
    uniforms: { uTime: { value: 0 }, uFreeze: { value: 0 }, uFlash: { value: 0 }, uOrigin: { value: new Vector2(3, 0) }, uShatter: { value: 0 } },
    vertexShader: /* glsl */`
      uniform float uTime, uFreeze;
      varying vec3 vW; varying vec3 vNrm;
      void main(){
        vec3 p = position;
        float amp = 1. - uFreeze*.94;
        float t = uTime;
        float h = 0.; vec2 g = vec2(0.);
        // few directional waves, analytic normal
        vec2 d1 = normalize(vec2(1.,.4)); float f1 = .55; float a1 = .26;
        vec2 d2 = normalize(vec2(-.5,1.)); float f2 = .9; float a2 = .15;
        vec2 d3 = normalize(vec2(.2,-1.)); float f3 = 1.7; float a3 = .07;
        float ph1 = dot(p.xz,d1)*f1 + t*.9; float ph2 = dot(p.xz,d2)*f2 + t*1.2; float ph3 = dot(p.xz,d3)*f3 + t*1.7;
        h = sin(ph1)*a1 + sin(ph2)*a2 + sin(ph3)*a3;
        g = d1*cos(ph1)*a1*f1 + d2*cos(ph2)*a2*f2 + d3*cos(ph3)*a3*f3;
        p.y += h*amp;
        vNrm = normalize(vec3(-g.x*amp, 1., -g.y*amp));
        vec4 wp = modelMatrix * vec4(p,1.);
        vW = wp.xyz;
        gl_Position = projectionMatrix * viewMatrix * wp;
      }
    `,
    fragmentShader: /* glsl */`
      uniform float uTime, uFreeze, uFlash, uShatter; uniform vec2 uOrigin;
      varying vec3 vW; varying vec3 vNrm;
      ${GLSL_NOISE}
      vec2 voro2(vec2 x){
        vec2 p = floor(x), f = fract(x); vec2 r = vec2(8.);
        for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++){
          vec2 g = vec2(float(i),float(j)); vec3 o = h33(vec3(p+g, 3.));
          float d = length(g + o.xy - f);
          if(d<r.x){ r.y=r.x; r.x=d; } else if(d<r.y){ r.y=d; }
        }
        return r;
      }
      void main(){
        vec3 N = normalize(vNrm); vec3 V = normalize(cameraPosition - vW);
        float ndv = clamp(dot(N,V),0.,1.);
        float fres = pow(1.-ndv, 4.);
        vec3 bg = vec3(.008,.027,.06);
        vec3 deep = vec3(.01,.07,.16);
        vec3 sky = vec3(.10,.26,.46);
        vec3 col = mix(deep, sky, fres*.9);
        vec3 L = normalize(vec3(-.5,.35,-.8));
        vec3 R = reflect(-L, N);
        float sp = pow(max(dot(R,V),0.), 140.);
        col += sp*vec3(.7,.9,1.)*1.3;
        col += (fbm(vec3(vW.xz*.6, uTime*.15))-.5)*.06;

        // ice sheet, rippling out from the freeze origin
        float dist = distance(vW.xz, uOrigin);
        float front = uFreeze*55.;
        float fz = 1. - smoothstep(front-3., front, dist);
        float edge = smoothstep(front-6., front-2., dist) * (1.-smoothstep(front-2., front, dist));
        vec2 v = voro2(vW.xz*.7);
        float cr = 1. - smoothstep(0., .07, v.y - v.x);
        vec2 v2 = voro2(vW.xz*2.3 + 5.);
        float cr2 = 1. - smoothstep(0., .06, v2.y - v2.x);
        float fr = fbm(vec3(vW.xz*1.4, 2.));
        vec3 ice = mix(vec3(.10,.30,.56), vec3(.70,.90,1.), fr*.9 + .1);
        ice += (cr*.4 + cr2*.18) * vec3(.6,.85,1.);
        ice += pow(max(dot(R,V),0.), 40.)*.6 + fres*.3;
        ice *= .62;
        col = mix(col, ice, fz);
        col += edge*vec3(.6,.9,1.)*.9;
        col += uFlash*.25*vec3(.4,.7,1.)*fz;

        // fog into the background colour
        float fd = length(vW - cameraPosition);
        float fog = smoothstep(14., 70., fd);
        col = mix(col, bg, fog);
        // fade the far edges so no hard border exists
        gl_FragColor = vec4(col, 1.);
      }
    `
  });
  const water = new Mesh(waterGeo, waterMat);
  water.position.set(0, WATER_Y, -14);

  const stage = new Group();
  stage.add(bubbles);
  stage.add(heroMesh);
  scene.add(water);
  scene.add(stage);

  /* ---------------------------------------------------------------- layout */
  let W = 1, H = 1, portrait = false, heroR = 1.6, heroX = 2.6, heroY = 2.25;
  function layout() {
    W = canvas.clientWidth || window.innerWidth;
    H = canvas.clientHeight || window.innerHeight;
    const dpr = Math.min(window.devicePixelRatio || 1, W > 1500 ? 1.5 : 1.8);
    renderer.setPixelRatio(dpr);
    renderer.setSize(W, H, false);
    camera.aspect = W / H;
    portrait = camera.aspect < 0.95;
    const visH = 2 * Math.tan((camera.fov * Math.PI) / 360) * 10;
    const visW = visH * camera.aspect;
    if (portrait) {
      heroR = Math.min(1.15, visW * 0.28);
      heroX = 0; heroY = 3.15;
    } else {
      heroR = Math.min(1.9, visH * 0.27);
      heroX = visW * 0.215; heroY = 2.2;
    }
    bubbleMat.uniforms.uSpread.value = portrait ? visW * 0.46 : visW * 0.2;
    bubbleMat.uniforms.uSize.value = portrait ? 0.5 : 1;
    bubbleMat.uniforms.uH.value = portrait ? 5.0 : 6.2;
    stage.position.set(heroX, 0, 0);
    camera.updateProjectionMatrix();
    waterMat.uniforms.uOrigin.value.set(heroX, 0);
  }
  layout();
  window.addEventListener("resize", layout);

  /* ---------------------------------------------------------------- scroll + pointer */
  let progress = 0, progressS = 0;
  function readProgress() {
    const r = pin.getBoundingClientRect();
    const total = Math.max(1, r.height - window.innerHeight);
    progress = clamp(-r.top / total);
  }
  readProgress();
  window.addEventListener("scroll", readProgress, { passive: true });

  let px = 0, py = 0, pxS = 0, pyS = 0;
  window.addEventListener("pointermove", (e) => {
    px = (e.clientX / window.innerWidth) * 2 - 1;
    py = (e.clientY / window.innerHeight) * 2 - 1;
  }, { passive: true });

  /* ---------------------------------------------------------------- DOM hooks */
  const textEls = Array.from(document.querySelectorAll("[data-hero-in]"));
  const slogan = document.getElementById("heroCopy");
  const cue = document.getElementById("scrollCue");
  const stageEl = document.getElementById("heroStage");
  let textShown = false, introDone = false;

  /* ---------------------------------------------------------------- loop */
  let visible = true;
  new IntersectionObserver((es) => { visible = es[0].isIntersecting; }, { threshold: 0 }).observe(pin);

  const startAt = performance.now();
  // jump straight to the final state if the page was restored mid-scroll or motion is reduced
  const skipIntro = reduced || window.scrollY > 40;
  let last = startAt, simTime = skipIntro ? T_FREEZE + 3 : 0, frozenAt = null;
  let prevP = 0, shake = 0;

  function frame(now) {
    requestAnimationFrame(frame);
    if (!visible) { last = now; return; }
    const dt = Math.min(0.05, (now - last) / 1000); last = now;
    simTime += dt;
    const t = simTime;
    const clock = now / 1000;

    // intro timeline
    const bt = Math.min(t, T_FREEZE);
    const fz = clamp((t - T_FREEZE) / T_FREEZE_LEN);
    const freeze = easeOut3(fz);
    const flash = t > T_FREEZE ? Math.exp(-(t - T_FREEZE) * 5.5) : 0;

    if (!textShown && t >= T_TEXT) {
      textShown = true;
      revealText();
    }
    if (!introDone && t >= T_TEXT + 1.2) {
      introDone = true;
      root.classList.add("hero-intro-done");
    }

    // scroll mapping (only once the ice has formed)
    progressS += (progress - progressS) * Math.min(1, dt * 7);
    const p = introDone || skipIntro ? progressS : 0;
    const crack = smooth(0.0, 0.46, p);
    const shatter = smooth(0.46, 0.86, p);
    shake += (Math.abs(progress - prevP) * 60 - shake) * 0.2; prevP = progress;
    const stress = crack * (1 - shatter) * clamp(shake, 0, 1);

    // hero bubble rise
    const rise = easeOut3(clamp((t - 0.45) / 2.5));
    const bornScale = easeOut5(clamp((t - 0.45) / 1.1));
    const wobble = t < T_FREEZE ? 1 + Math.sin(t * 6.3) * 0.035 * (1 - rise * 0.6) : 1;
    const punch = 1 + flash * 0.05;
    const heroYNow = WATER_Y + (heroY - WATER_Y) * rise + (t > T_FREEZE ? Math.sin(clock * 0.8) * 0.035 : 0);
    const pressure = 1 + crack * 0.06 * (1 - shatter);
    heroMesh.position.set(0, heroYNow, 0);
    const sc = heroR * bornScale * punch * pressure;
    heroMesh.scale.set(sc / wobble, sc * wobble, sc / wobble);
    heroMesh.position.x += (Math.random() - 0.5) * stress * 0.05;
    heroMesh.position.y += (Math.random() - 0.5) * stress * 0.05;
    heroMesh.rotation.y = pxS * 0.18 + crack * 0.0;
    heroMesh.rotation.x = pyS * 0.1;
    if (shatter > 0 && heroMat.side !== DoubleSide) { heroMat.side = DoubleSide; heroMat.depthWrite = false; heroMat.needsUpdate = true; }
    if (shatter <= 0 && heroMat.side !== FrontSide) { heroMat.side = FrontSide; heroMat.depthWrite = true; heroMat.needsUpdate = true; }

    const hu = heroMat.uniforms;
    hu.uTime.value = clock; hu.uFreeze.value = freeze; hu.uFlash.value = flash; hu.uCrack.value = crack; hu.uShatter.value = shatter;
    const bu = bubbleMat.uniforms;
    bu.uBT.value = bt; bu.uTime.value = clock; bu.uFreeze.value = freeze; bu.uFlash.value = flash; bu.uShatter.value = shatter;
    const wu = waterMat.uniforms;
    wu.uTime.value = t < T_FREEZE ? t : T_FREEZE + (t - T_FREEZE) * 0.02; wu.uFreeze.value = freeze; wu.uFlash.value = flash;

    // camera: gentle parallax + push in while the bubble breaks
    pxS += (px - pxS) * 0.05; pyS += (py - pyS) * 0.05;
    const push = smooth(0.1, 0.9, p);
    camera.position.set(camBase.x + pxS * 0.35, camBase.y - pyS * 0.15 - push * 0.2, camBase.z - push * 2.2 + (Math.random() - .5) * stress * 0.05);
    camera.lookAt(camTarget.x + pxS * 0.1, camTarget.y + push * 0.2, camTarget.z);

    // the 3D canvas fades out as the products section takes over
    const out = smooth(0.8, 0.97, progressS);
    canvas.style.opacity = String(1 - out);
    stageEl.style.setProperty("--p", p.toFixed(4));

    // slogan leaves to the left while the ice cracks
    const textOut = smooth(0.08, 0.5, p);
    if (slogan) {
      slogan.style.opacity = String(1 - textOut);
      slogan.style.transform = `translate3d(${(-textOut * 90).toFixed(1)}px,0,0)`;
      slogan.style.filter = textOut > 0.01 ? `blur(${(textOut * 10).toFixed(1)}px)` : "";
      slogan.style.pointerEvents = textOut > 0.6 ? "none" : "";
    }
    if (cue) cue.style.opacity = String(introDone ? 1 - smooth(0.0, 0.05, progress) : 0);

    renderer.render(scene, camera);
  }
  requestAnimationFrame((n) => { last = n; frame(n); });

  if (skipIntro) { revealText(); root.classList.add("hero-intro-done"); }
}
