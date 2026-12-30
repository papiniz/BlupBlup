import {
  WebGLRenderer, Scene, PerspectiveCamera, CubeCamera, WebGLCubeRenderTarget, WebGLRenderTarget,
  Mesh, Group, IcosahedronGeometry, SphereGeometry, BufferGeometry, BufferAttribute,
  InstancedBufferGeometry, InstancedBufferAttribute, ShaderMaterial, Vector2, Vector3, Matrix4, Color,
  HalfFloatType, LinearFilter, LinearMipmapLinearFilter, DoubleSide, FrontSide, BackSide, AdditiveBlending
} from "three";

window.__heroOk = true;

const root = document.documentElement;
const pin = document.getElementById("top");
const canvas = document.getElementById("heroCanvas");
const reduced = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
const small = window.matchMedia("(max-width: 760px)").matches;

const T_FREEZE = 3.3;
const T_FREEZE_LEN = 0.55;
const T_TEXT = T_FREEZE + 0.35;
const WATER_Y = -0.8;
const MOON = new Vector3(-0.02, 0.27, -1).normalize();

const clamp = (v, a = 0, b = 1) => Math.min(b, Math.max(a, v));
const smooth = (a, b, v) => { const t = clamp((v - a) / (b - a)); return t * t * (3 - 2 * t); };
const easeOut3 = (t) => 1 - Math.pow(1 - t, 3);
const easeOut5 = (t) => 1 - Math.pow(1 - t, 5);

const revealText = () => root.classList.add("hero-ready");
setTimeout(revealText, 9000);

const NOISE = `
float h13(vec3 p){ p = fract(p*.1031); p += dot(p, p.zyx+31.32); return fract((p.x+p.y)*p.z); }
vec3 h33(vec3 p){ p = fract(p*vec3(.1031,.1030,.0973)); p += dot(p, p.yxz+33.33); return fract((p.xxy+p.yxx)*p.zyx); }
float vnoise(vec3 p){
  vec3 i = floor(p), f = fract(p); f = f*f*(3.-2.*f);
  float a = mix(mix(h13(i),h13(i+vec3(1,0,0)),f.x), mix(h13(i+vec3(0,1,0)),h13(i+vec3(1,1,0)),f.x), f.y);
  float b = mix(mix(h13(i+vec3(0,0,1)),h13(i+vec3(1,0,1)),f.x), mix(h13(i+vec3(0,1,1)),h13(i+vec3(1,1,1)),f.x), f.y);
  return mix(a,b,f.z);
}
float fbm(vec3 p){ float s=0., a=.5; for(int i=0;i<4;i++){ s+=a*vnoise(p); p*=2.03; a*=.5; } return s/.9375; }
vec3 ngrad(vec3 p){
  float c = vnoise(p); float e = .18;
  return (vec3(vnoise(p+vec3(e,0,0)), vnoise(p+vec3(0,e,0)), vnoise(p+vec3(0,0,e))) - c)/e;
}
float ggx(vec3 N, vec3 V, vec3 L, float rough){
  vec3 H = normalize(V+L); float a = rough*rough; float nh = max(dot(N,H),0.);
  float d = nh*nh*(a*a-1.)+1.;
  float D = a*a/(3.14159*d*d);
  float F = .04+.96*pow(1.-max(dot(V,H),0.),5.);
  return D*F*max(dot(N,L),0.)/(4.*max(dot(N,V),.12));
}
`;

const SKY_FRAG = `
uniform vec3 uMoon;
varying vec3 vDir;
${NOISE}
float ridge(float az, float k){
  float big = smoothstep(.34,.74, fbm(vec3(az*(3.1+k*1.7)+k*9.7, k*4., 0.)));
  float pk = 1.-abs(2.*vnoise(vec3(az*(10.+k*5.)+k*3., 2., k))-1.);
  float fine = 1.-abs(2.*vnoise(vec3(az*44.+k*17., 5., k))-1.);
  return .006 + (.092-k*.04)*big*(.45+.55*pk*pk) + .006*fine*big;
}
void main(){
  vec3 d = normalize(vDir);
  float y = d.y;
  float az = atan(d.x, -d.z);
  vec3 zen = vec3(.0016,.0042,.0125);
  vec3 mid = vec3(.0045,.019,.047);
  vec3 hor = vec3(.026,.088,.15);
  vec3 col = mix(hor, mid, smoothstep(0.,.17,y));
  col = mix(col, zen, smoothstep(.12,.62,y));
  col += vec3(.018,.07,.09)*exp(-abs(y)*24.);
  float md = max(dot(d,uMoon),0.);
  col += vec3(.16,.28,.42)*pow(md,55.)*.3 + vec3(.3,.46,.62)*pow(md,900.)*.5;
  float aur = 0.;
  if(y>.015){
    for(int i=0;i<3;i++){
      float fi = float(i);
      float base = .12 + fi*.085 + .06*sin(az*(1.9+fi*.6)+fi*2.4) + .1*(fbm(vec3(az*1.8+fi*5.,fi,0.))-.5);
      float dy = y-base;
      float prof = dy>0. ? exp(-dy*(13.-fi*2.5)) : exp(dy*80.);
      float rays = .25 + 1.6*pow(fbm(vec3(az*30.+fi*11., y*3., fi)),3.)*2.4;
      float pm = smoothstep(.36,.68,fbm(vec3(az*2.4-fi*3., 1.5+fi, 0.)));
      float a = prof*rays*pm*(1.-fi*.22);
      vec3 ac = mix(vec3(.03,.6,.36), vec3(.04,.2,.7), smoothstep(-.01,.1,dy));
      if(i==2) ac = vec3(.12,.12,.5);
      col += ac*a*.3;
      aur += a;
    }
  }
  float cl = smoothstep(.5,.82,fbm(vec3(az*3.4, y*42., 2.)))*smoothstep(.02,.055,y)*smoothstep(.18,.075,y);
  col = mix(col, vec3(.014,.042,.08)+vec3(.12,.2,.3)*pow(md,10.), cl*.55);
  float ang = acos(clamp(dot(d,uMoon),-1.,1.));
  float disc = smoothstep(.0222,.0205,ang);
  if(disc>0.){
    float maria = smoothstep(.45,.68,fbm(d*95.));
    float crater = .9+.3*fbm(d*330.);
    col = mix(col, vec3(3.4,3.8,4.5)*crater*(1.-maria*.34), disc);
  }
  for(int i=0;i<2;i++){
    float k = float(i);
    float h = ridge(az,k);
    if(y<h && y>-.02){
      float dh = ridge(az+.006,k)-ridge(az-.006,k);
      float lit = clamp(.5 + dh*sign(az)*55., 0., 1.);
      float depth = clamp((h-y)/max(h,.001),0.,1.);
      float strata = fbm(vec3(az*60., y*260., k));
      float snow = smoothstep(.72,.12, depth + (strata-.5)*.9);
      vec3 rock = mix(vec3(.0045,.015,.032), vec3(.012,.036,.068), lit);
      vec3 cap = mix(vec3(.03,.085,.15), vec3(.19,.31,.45), lit)*(.75+.5*strata);
      vec3 m = mix(rock, cap, snow);
      float haze = smoothstep(.028,-.004,y)*.75 + (1.-k)*.34;
      col = mix(m, hor*.95, clamp(haze,0.,1.));
      aur = 0.;
    }
  }
  if(y<0.){
    vec3 sea = mix(hor*.8, vec3(.002,.014,.03), smoothstep(0.,-.16,y));
    sea += vec3(.2,.34,.5)*pow(max(dot(vec3(d.x,-d.y,d.z),uMoon),0.),70.)*(.3+.7*vnoise(vec3(az*60.,y*400.,0.)));
    col = mix(col, sea, smoothstep(0.,-.006,y));
    aur = 0.;
  }
  gl_FragColor = vec4(col, clamp(aur,0.,1.));
}
`;

const FULL_VERT = `
varying vec2 vUv;
void main(){ vUv = position.xy*.5+.5; gl_Position = vec4(position.xy, 1., 1.); }
`;

const BG_FRAG = `
uniform samplerCube uSky; uniform float uTime; uniform mat4 uInvProj; uniform mat4 uCamWorld;
varying vec2 vUv;
${NOISE}
float stars(vec3 d, float scale, float th){
  vec3 p = d*scale; vec3 c = floor(p); float h = h13(c);
  if(h<th) return 0.;
  vec3 o = fract(p)-.5 - (h33(c)-.5)*.45;
  return smoothstep(.26,0.,length(o))*(h-th)/(1.-th);
}
void main(){
  vec4 v = uInvProj*vec4(vUv*2.-1., 1., 1.);
  vec3 d = normalize((uCamWorld*vec4(v.xyz/v.w, 0.)).xyz);
  vec4 s = textureLod(uSky, d, 0.);
  vec3 col = s.rgb;
  float sh = vnoise(vec3(atan(d.x,-d.z)*38., d.y*6.-uTime*.3, uTime*.25));
  col += s.rgb*s.a*(sh-.5)*1.1;
  float above = smoothstep(.07,.2,d.y)*(1.-smoothstep(.02,.5,s.r));
  float tw = .72+.28*sin(uTime*1.8+h13(floor(d*260.))*40.);
  col += vec3(.8,1.,1.35)*(stars(d,420.,.9962)*1.5 + stars(d,210.,.9975)*2.6)*above*tw;
  gl_FragColor = vec4(col,1.);
}
`;

const WATER_VERT = `
uniform float uTime, uFreeze;
varying vec3 vW;
void main(){
  vec3 p = position;
  float amp = (1.-uFreeze*.92)*smoothstep(70.,8.,length(p.xz-vec2(0.,8.)));
  float h = sin(dot(p.xz,vec2(.51,.2))+uTime*.9)*.12 + sin(dot(p.xz,vec2(-.4,.8))+uTime*1.25)*.07 + sin(dot(p.xz,vec2(.34,-1.66))+uTime*1.7)*.035;
  p.y += h*amp;
  vec4 wp = modelMatrix*vec4(p,1.);
  vW = wp.xyz;
  gl_Position = projectionMatrix*viewMatrix*wp;
}
`;

const WATER_FRAG = `
uniform samplerCube uSky; uniform sampler2D uRefl; uniform vec2 uRes, uOrigin;
uniform float uTime, uFreeze, uFlash; uniform vec3 uMoon;
varying vec3 vW;
${NOISE}
vec2 waveGrad(vec2 p, float t){
  vec2 g = vec2(0.); float a = .11, f = .55; vec2 dir = vec2(1.,.35);
  for(int i=0;i<6;i++){
    dir = mat2(.36,.93,-.93,.36)*dir;
    vec2 n = normalize(dir);
    float ph = dot(p,n)*f + t*sqrt(f*9.8)*.42 + float(i)*1.7;
    g += n*cos(ph)*a*f;
    f *= 1.72; a *= .56;
  }
  return g;
}
vec2 voro2(vec2 x){
  vec2 p = floor(x), f = fract(x); vec2 r = vec2(8.);
  for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++){
    vec2 g = vec2(float(i),float(j)); vec3 o = h33(vec3(p+g,3.));
    float d = length(g+o.xy-f);
    if(d<r.x){ r.y=r.x; r.x=d; } else if(d<r.y){ r.y=d; }
  }
  return r;
}
void main(){
  vec3 toCam = cameraPosition-vW; float dist = length(toCam); vec3 V = toCam/dist;
  vec2 p = vW.xz;
  float near = 1./(1.+dist*dist*.0018);
  float front = uFreeze*70.;
  float od = distance(p,uOrigin) + (fbm(vec3(p*.6,0.))-.5)*3.;
  float fz = uFreeze>0. ? 1.-smoothstep(front-3., front, od) : 0.;
  float edge = uFreeze>0. ? smoothstep(front-6., front-2., od)*(1.-smoothstep(front-2., front, od)) : 0.;

  float wt = uTime;
  vec2 g = waveGrad(p, wt)*(1.-fz*.93);
  vec3 ng = ngrad(vec3(p*2.6, wt*.7*(1.-fz)));
  g += ng.xy*mix(.075,.012,fz)*near;
  g += ngrad(vec3(p*11., wt*1.3*(1.-fz))).xy*mix(.022,.01,fz)*near*near;
  vec3 N = normalize(vec3(-g.x, 1., -g.y));
  float ndv = clamp(dot(N,V),0.,1.);
  float F = .02+.98*pow(1.-ndv,5.);
  vec3 R = reflect(-V,N); R.y = abs(R.y)+.003;
  float rough = mix(.05,.3,smoothstep(8.,90.,dist));
  vec3 sky = textureLod(uSky, R, rough*6.).rgb;
  vec2 uv = gl_FragCoord.xy/uRes + N.xz*vec2(.09,.14)/(1.+dist*.08);
  vec4 r = texture(uRefl, clamp(uv, .002, .998));
  vec3 refl = r.rgb + sky*(1.-r.a);

  vec3 water = vec3(.0008,.009,.02) + vec3(.001,.022,.034)*pow(1.-ndv,2.);
  vec3 col = mix(water, refl, clamp(F*1.15+.07+r.a*.18, 0., 1.));
  col += vec3(1.3,1.75,2.3)*ggx(N,V,uMoon,.09+rough*.35)*1.3;

  if(fz>0.){
    float cloud = fbm(vec3(p*.85, 4.));
    float deepv = fbm(vec3(p*.3 - V.xz*1.6, 8.));
    vec3 ice = vec3(.002,.017,.042) + vec3(.008,.06,.115)*smoothstep(.35,.85,deepv) + vec3(.02,.06,.1)*smoothstep(.55,.9,cloud);
    ice = mix(ice, refl, clamp(F*1.1+.16+r.a*.3, 0., 1.));
    vec2 v1 = voro2(p*.42 + ng.xy*.08);
    float e1 = v1.y-v1.x; float w1 = fwidth(e1)+.004;
    float l1 = (1.-smoothstep(.006, .006+w1*1.5, e1))*near;
    vec2 v2 = voro2(p*1.55+5.);
    float e2 = v2.y-v2.x; float w2 = fwidth(e2)+.004;
    float l2 = (1.-smoothstep(.004, .004+w2*1.5, e2))*near*smoothstep(.45,.75,cloud);
    ice += vec3(.1,.27,.44)*(l1+l2*.55) + vec3(.008,.035,.07)*exp(-e1*16.)*near;
    float drift = fbm(vec3(p*.19, 0.)) + .3*fbm(vec3(p*1.5, 1.)) - .16;
    float snow = smoothstep(.5,.66,drift);
    vec3 sg = ngrad(vec3(p*3.1, 2.))*.16 + ngrad(vec3(p*13., 3.))*.08*near;
    vec3 Ns = normalize(vec3(-sg.x,1.,-sg.y));
    vec3 L = normalize(vec3(-.45,.55,.3));
    vec3 snowCol = vec3(.045,.1,.19) + vec3(.13,.22,.34)*max(dot(Ns,L),0.) + vec3(.2,.3,.45)*ggx(Ns,V,uMoon,.55);
    float gl = step(.9965, h13(floor(vec3(p*38.,0.))))*near;
    snowCol += vec3(.9,1.2,1.6)*gl*(.3+.7*pow(max(dot(reflect(-V,Ns),uMoon),0.),8.));
    ice = mix(ice, snowCol, snow*.92);
    ice += vec3(1.3,1.75,2.3)*ggx(N,V,uMoon,.14)*(1.-snow);
    col = mix(col, ice, fz);
  }
  col += edge*vec3(.35,.65,.95) + uFlash*vec3(.06,.13,.22)*fz;

  vec3 hz = normalize(vec3(-V.x, .004, -V.z));
  col = mix(col, textureLod(uSky, hz, 2.5).rgb, smoothstep(20.,150.,dist));
  gl_FragColor = vec4(col,1.);
}
`;

const BERG_VERT = `
uniform float uFlipY;
varying vec3 vW; varying vec3 vN; varying vec3 vO;
void main(){
  vec4 wp = modelMatrix*vec4(position,1.);
  vW = wp.xyz; vO = position;
  vN = normalize(mat3(modelMatrix)*(normal/vec3(dot(modelMatrix[0].xyz,modelMatrix[0].xyz), dot(modelMatrix[1].xyz,modelMatrix[1].xyz), dot(modelMatrix[2].xyz,modelMatrix[2].xyz))*dot(modelMatrix[0].xyz,modelMatrix[0].xyz)));
  gl_Position = projectionMatrix*viewMatrix*wp;
}
`;

const BERG_FRAG = `
uniform samplerCube uSky; uniform float uFlipY, uFlash; uniform vec3 uMoon;
varying vec3 vW; varying vec3 vN; varying vec3 vO;
${NOISE}
void main(){
  vec3 flip = vec3(1., uFlipY, 1.);
  vec3 N = normalize(vN*flip);
  vec3 toCam = cameraPosition-vW; float dist = length(toCam); vec3 V = (toCam/dist)*flip;
  vec3 bump = ngrad(vO*5.)*.22 + ngrad(vO*17.)*.1;
  N = normalize(N - bump + N*dot(N,bump));
  float wy = uFlipY<0. ? -1.6-vW.y : vW.y;
  float ndv = clamp(dot(N,V),0.,1.);
  float F = .03+.97*pow(1.-ndv,5.);
  vec3 L = normalize(vec3(-.5,.55,.35));
  float dif = clamp(dot(N,L)*.7+.3, 0., 1.);
  float back = pow(clamp(dot(-V,uMoon)*.5+.5,0.,1.),3.);
  vec3 amb = textureLod(uSky, vec3(N.x, abs(N.y)*.6+.25, N.z), 7.).rgb;
  float snow = smoothstep(.35,.75, N.y + (fbm(vO*6.)-.5)*.8);
  vec3 ice = vec3(.006,.045,.095) + vec3(.01,.13,.2)*pow(1.-ndv,1.5) + vec3(.02,.14,.22)*back*(1.-ndv);
  ice += vec3(.02,.09,.16)*dif*(.6+.8*fbm(vO*3.));
  vec3 sn = vec3(.05,.11,.2) + vec3(.2,.32,.48)*dif;
  vec3 col = mix(ice, sn, snow) + amb*.55;
  col = mix(col, textureLod(uSky, reflect(-V,N), 2.).rgb, F*(1.-snow*.7));
  col += vec3(1.,1.4,2.)*ggx(N,V,uMoon,.25)*.8;
  col += vec3(.02,.12,.18)*exp(-abs(wy+.8)*7.);
  col += uFlash*vec3(.05,.1,.18);
  if(uFlipY<0. && vW.y>-.8) discard;
  vec3 hz = normalize(vec3(-V.x, .012, -V.z));
  col = mix(col, textureLod(uSky, hz, 2.5).rgb, smoothstep(22.,130.,dist));
  gl_FragColor = vec4(col,1.);
}
`;

const WARP = `
vec3 warp(vec3 p){
  return p + .055*vec3(sin(7.1*p.y+3.*p.z), sin(8.3*p.z+2.*p.x), sin(6.7*p.x+4.*p.y))
           + .022*vec3(sin(23.*p.z+5.*p.y), sin(27.*p.x+3.*p.z), sin(25.*p.y+2.*p.x));
}
`;

const HERO_VERT = `
attribute vec3 aCenter; attribute vec3 aSeedA; attribute vec3 aSeedB; attribute vec3 aRand;
uniform float uShatter; uniform vec3 uImpact;
varying vec3 vW; varying vec3 vN; varying vec3 vObj; varying vec3 vSA; varying vec3 vSB; varying vec3 vRand; varying float vFade;
mat3 rotAxis(vec3 ax, float an){
  ax = normalize(ax); float s = sin(an), c = cos(an), t = 1.-c;
  return mat3(t*ax.x*ax.x+c, t*ax.x*ax.y+s*ax.z, t*ax.x*ax.z-s*ax.y,
              t*ax.x*ax.y-s*ax.z, t*ax.y*ax.y+c, t*ax.y*ax.z+s*ax.x,
              t*ax.x*ax.z+s*ax.y, t*ax.y*ax.z-s*ax.x, t*ax.z*ax.z+c);
}
void main(){
  float delay = aRand.x*.16 + .09*distance(aCenter, uImpact);
  float k = clamp((uShatter-delay)/(1.-delay), 0., 1.);
  float e = 1.-pow(1.-k,3.);
  vec3 dir = normalize(aCenter + (aRand-.5)*.7 + vec3(0.,.1,.22));
  mat3 R = rotAxis(aRand*2.-1.+.001, k*(1.3+aRand.y*5.));
  vec3 p = aCenter + R*(position-aCenter)*(1.-.4*smoothstep(.6,1.,k)) + dir*e*(1.3+aRand.y*4.6);
  p.y -= k*k*(1.1+aRand.z*1.7);
  p.z += e*2.5*aRand.z;
  vN = mat3(modelMatrix)*(R*normalize(position));
  vObj = position; vSA = aSeedA; vSB = aSeedB; vRand = aRand;
  vFade = 1.-smoothstep(.6,1.,k);
  vec4 wp = modelMatrix*vec4(p,1.);
  vW = wp.xyz;
  gl_Position = projectionMatrix*viewMatrix*wp;
}
`;

const HERO_FRAG = `
uniform samplerCube uSky; uniform float uTime, uFreeze, uFlash, uCrack, uShatter, uRadius, uFlipY;
uniform vec3 uImpact, uMoon, uCenter;
varying vec3 vW; varying vec3 vN; varying vec3 vObj; varying vec3 vSA; varying vec3 vSB; varying vec3 vRand; varying float vFade;
${NOISE}
${WARP}
vec3 env(vec3 d, float lod){ d.y *= uFlipY; return textureLod(uSky, d, lod).rgb; }
vec3 exitRay(vec3 T, vec3 n2, float ior){
  vec3 o = refract(T, -n2, ior);
  if(dot(o,o)<.001) o = reflect(T, -n2);
  return o;
}
void main(){
  if(uFlipY<0. && vW.y>-.8) discard;
  vec3 N = normalize(vN); vec3 V = normalize(cameraPosition-vW);
  if(!gl_FrontFacing) N = -N;
  vec3 on = normalize(vObj);
  float t = on.y*.5+.5;
  float fx = uFreeze*1.35 - t*.35;
  float fz = smoothstep(0.,.22,fx);

  float dI = distance(on,uImpact) + (fbm(on*4.)-.5)*.55;
  float reach = uCrack*2.6;
  float inR = uCrack>.001 ? 1.-smoothstep(reach-.25, reach, dI) : 0.;
  vec3 q = warp(on);
  float edge = abs(distance(q,vSA)-distance(q,vSB));
  float aa = fwidth(edge)+.0006;

  float fr = fbm(on*3.1+1.7);
  float v1 = pow(1.-abs(2.*vnoise(on*11.+fr*4.)-1.), 7.);
  float v2 = pow(1.-abs(2.*vnoise(on*27.+fr*7.)-1.), 6.);
  float rim = 1.-abs(dot(N,V));
  float frostMask = smoothstep(.48,.86, fr + (1.-t)*.26 + rim*.2 - .1)*fz;
  float frost = frostMask*clamp(.28+v1*.8+v2*.55, 0., 1.);
  vec3 bump = ngrad(on*5.)*.022 + ngrad(on*17.)*.014 + ngrad(on*52.)*.008*(.4+frost*3.);
  vec3 Nr = normalize(N - (bump - N*dot(N,bump))*fz*(1.+frost*1.6));
  Nr = normalize(Nr + (vSA-on)*.42*inR*smoothstep(0.,.6,uCrack));

  float ndv = clamp(dot(Nr,V),0.,1.);
  float F = .02+.98*pow(1.-ndv,5.);
  vec3 R = reflect(-V,Nr);
  vec3 refl = env(R, frost*3.5);
  vec3 wN = vec3(Nr.x, Nr.y*uFlipY, Nr.z), wV = vec3(V.x, V.y*uFlipY, V.z);
  vec3 key = normalize(vec3(-.55,.72,.55));
  vec3 spec = vec3(.9,1.25,1.8)*ggx(wN,wV,key,.13+frost*.4)*1.8 + vec3(1.4,1.8,2.4)*ggx(wN,wV,uMoon,.1+frost*.4);
  spec += vec3(.1,.7,.55)*ggx(wN,wV,normalize(vec3(.9,.25,-.2)),.3)*.9;

  float film = 300. + 320.*fbm(on*2.2+vec3(0.,-uTime*.22,uTime*.1)) + 220.*(1.-t);
  vec3 phase = 12.566*1.33*film*sqrt(1.-(1.-ndv*ndv)/1.77)/vec3(650.,532.,450.);
  vec3 interf = .5-.5*cos(phase);
  float Fs = .045+.955*pow(1.-ndv,3.2);
  vec3 liq = env(R,0.)*interf*Fs*3.4 + env(R,0.)*Fs*.35 + interf*Fs*vec3(.09,.15,.24) + spec*.9;
  float liqA = clamp(Fs*.65+.025, 0., 1.);

  vec3 col = liq; float a = liqA;
  if(fz>0.){
    vec3 T = refract(-V, Nr, 1./1.31);
    float path = max(-2.*dot(vW-uCenter, T), .02*uRadius);
    vec3 n2 = normalize(vW+T*path-uCenter);
    float blur = frost*4.5;
    vec3 trans = vec3(env(exitRay(T,n2,1.292),blur).r, env(exitRay(T,n2,1.312),blur).g, env(exitRay(T,n2,1.338),blur).b);
    float thick = path/(2.*uRadius);
    trans = trans*1.25*exp(-thick*vec3(1.05,.42,.18)) + vec3(.003,.035,.085)*thick;
    float inc = 0.;
    for(int i=0;i<5;i++){
      vec3 s = (vW + T*path*(float(i)+.5)/5. - uCenter)/uRadius;
      inc += smoothstep(.76,.9,vnoise(s*9.+3.))*(1.-float(i)*.13);
      trans += vec3(.002,.018,.035)*smoothstep(.45,.8,fbm(s*2.4));
    }
    trans += vec3(.09,.2,.32)*inc*.3;
    trans += vec3(.02,.16,.27)*pow(clamp(dot(vec3(n2.x,n2.y*uFlipY,n2.z),-key),0.,1.),2.);
    vec3 ice = mix(trans, refl, clamp(F+.03,0.,1.)) + spec;
    vec3 frostCol = vec3(.09,.17,.28) + vec3(.34,.47,.62)*clamp(dot(wN,key)*.6+.4,0.,1.);
    ice = mix(ice, frostCol, frost*.72);
    ice += vec3(.05,.3,.5)*pow(1.-ndv,3.)*.9;
    col = mix(liq, ice, fz);
    a = mix(liqA, 1., fz);
  }
  float frontGlow = smoothstep(0.,.1,fx)*(1.-smoothstep(.1,.3,fx))*step(.001,uFreeze);
  col += frontGlow*vec3(.55,.9,1.2)*.9;
  col += uFlash*vec3(.25,.45,.7)*(.35+rim);

  float line = 0.;
  if(inR>0.){
    float w = .0016 + .0058*uCrack*(1.-smoothstep(0.,2.2,dI));
    line = (1.-smoothstep(w, w+aa*1.3, edge))*inR;
    float halo = exp(-edge*60.)*inR;
    col = mix(col, vec3(.85,1.2,1.55), line*.85);
    col += halo*vec3(.035,.14,.26) + line*vec3(.18,.34,.55);
    a = max(a, line);
  }

  float sh = smoothstep(0.,.07,uShatter);
  if(sh>0.){
    vec3 thin = env(refract(-V,Nr,.86), frost*3.)*vec3(.62,.86,1.05) + vec3(.004,.03,.065);
    vec3 shard = mix(thin, refl, clamp(F+.1,0.,1.)) + spec*1.4 + frost*vec3(.14,.24,.36);
    shard += (1.-smoothstep(0.,.02,edge))*vec3(.2,.4,.62);
    shard += pow(1.-ndv,2.)*vec3(.06,.25,.45);
    col = mix(col, shard, sh);
    a = mix(a, .8, sh);
  }
  gl_FragColor = vec4(col*(a<1.?mix(1.,vFade,sh):vFade), clamp(a*vFade,0.,1.));
}
`;

const DROP_VERT = `
attribute vec4 aA; attribute vec4 aB;
uniform float uBT, uShatter, uH, uWaterY, uSpread, uSize;
varying vec3 vN; varying vec3 vW; varying vec3 vC; varying vec3 vO; varying float vR; varying float vSeed;
void main(){
  float f = clamp((uBT-aA.w)*aA.z, 0., 1.);
  float grow = smoothstep(0.,.06,f)*(1.-smoothstep(.985,1.,f));
  float size = aB.x*grow*uSize;
  vec3 c = vec3(aA.x/4.6*uSpread, uWaterY+f*uH, aA.y);
  c.x += sin(uBT*aB.z+aB.y)*.18*f;
  c.z += cos(uBT*aB.z*.8+aB.y)*.12*f;
  vec3 p = position;
  float wob = 1.+sin(uBT*7.+aB.y)*.045;
  p.y *= wob; p.x /= wob;
  float k = clamp((uShatter-aB.w*.3)/.7, 0., 1.);
  vec3 dir = normalize(vec3(aA.x, f*uH-1.5, aA.y+2.)+.001);
  c += dir*(1.-pow(1.-k,3.))*(3.+aB.x*10.);
  size *= 1.-smoothstep(.15,.8,k);
  vec4 wp = modelMatrix*vec4(c+p*size, 1.);
  vW = wp.xyz; vC = (modelMatrix*vec4(c,1.)).xyz; vR = max(size,.001); vO = position; vSeed = aB.w;
  vN = mat3(modelMatrix)*normal;
  gl_Position = projectionMatrix*viewMatrix*wp;
}
`;

const DROP_FRAG = `
uniform samplerCube uSky; uniform float uTime, uFreeze, uFlash, uFlipY; uniform vec3 uMoon;
varying vec3 vN; varying vec3 vW; varying vec3 vC; varying vec3 vO; varying float vR; varying float vSeed;
${NOISE}
vec3 env(vec3 d, float lod){ d.y *= uFlipY; return textureLod(uSky, d, lod).rgb; }
void main(){
  if(uFlipY<0. && vW.y>-.8) discard;
  vec3 N = normalize(vN); vec3 V = normalize(cameraPosition-vW);
  float t = vO.y*.5+.5;
  float fz = smoothstep(0.,.2, uFreeze*1.4 - clamp((vC.y+1.)/7.,0.,1.)*.3 - (1.-t)*.0);
  float fr = fbm(vO*4.+vSeed*20.);
  float vein = pow(1.-abs(2.*vnoise(vO*12.+fr*4.+vSeed*9.)-1.), 7.);
  float frost = smoothstep(.5,.85, fr+(1.-t)*.22-.06)*clamp(.3+vein,0.,1.)*fz;
  vec3 bump = ngrad(vO*7.+vSeed*30.)*.03*fz;
  N = normalize(N-(bump-N*dot(N,bump))*(1.+frost*2.));
  float ndv = clamp(dot(N,V),0.,1.);
  vec3 R = reflect(-V,N);
  vec3 wN = vec3(N.x,N.y*uFlipY,N.z), wV = vec3(V.x,V.y*uFlipY,V.z);
  vec3 key = normalize(vec3(-.55,.72,.55));
  vec3 spec = vec3(.9,1.25,1.8)*ggx(wN,wV,key,.12+frost*.4)*1.6 + vec3(1.4,1.8,2.4)*ggx(wN,wV,uMoon,.1+frost*.3);

  float film = 280.+360.*fbm(vO*2.+vSeed*9.+vec3(0.,-uTime*.3,0.));
  vec3 interf = .5-.5*cos(12.566*1.33*film*sqrt(1.-(1.-ndv*ndv)/1.77)/vec3(650.,532.,450.));
  float Fs = .045+.955*pow(1.-ndv,3.);
  vec3 col = env(R,0.)*interf*Fs*3.4 + env(R,0.)*Fs*.35 + interf*Fs*vec3(.1,.17,.27) + spec;
  float a = clamp(Fs*.65+.03,0.,1.);
  if(fz>0.){
    vec3 T = refract(-V,N,1./1.31);
    float path = max(-2.*dot(vW-vC,T), .02*vR);
    vec3 n2 = normalize(vW+T*path-vC);
    vec3 o = refract(T,-n2,1.31);
    if(dot(o,o)<.001) o = reflect(T,-n2);
    float thick = path/(2.*vR);
    vec3 trans = env(o, frost*4.)*1.2*exp(-thick*vec3(.8,.3,.12)) + vec3(.003,.035,.08)*thick;
    trans += vec3(.02,.15,.26)*pow(clamp(dot(vec3(n2.x,n2.y*uFlipY,n2.z),-key),0.,1.),2.);
    float F = .02+.98*pow(1.-ndv,5.);
    vec3 ice = mix(trans, env(R,frost*3.), clamp(F+.04,0.,1.)) + spec;
    ice = mix(ice, vec3(.1,.18,.3)+vec3(.32,.45,.6)*clamp(dot(wN,key)*.6+.4,0.,1.), frost*.7);
    ice += vec3(.04,.26,.45)*pow(1.-ndv,3.);
    col = mix(col, ice, fz);
    a = mix(a, 1., fz);
  }
  col += uFlash*vec3(.2,.4,.65)*(.3+Fs);
  gl_FragColor = vec4(col, a);
}
`;

const DOWN_FRAG = `
uniform sampler2D uTex; uniform vec2 uTexel; uniform float uThresh;
varying vec2 vUv;
void main(){
  vec3 c = texture(uTex, vUv+uTexel*vec2(-1.,-1.)).rgb + texture(uTex, vUv+uTexel*vec2(1.,-1.)).rgb
         + texture(uTex, vUv+uTexel*vec2(-1.,1.)).rgb + texture(uTex, vUv+uTexel*vec2(1.,1.)).rgb;
  c *= .25;
  if(uThresh>0.){ float l = max(c.r,max(c.g,c.b)); c *= max(l-uThresh,0.)/max(l,.001); c = min(c, vec3(8.)); }
  gl_FragColor = vec4(c,1.);
}
`;

const UP_FRAG = `
uniform sampler2D uTex; uniform vec2 uTexel;
varying vec2 vUv;
void main(){
  vec3 c = texture(uTex, vUv+uTexel*vec2(-1.,0.)).rgb + texture(uTex, vUv+uTexel*vec2(1.,0.)).rgb
         + texture(uTex, vUv+uTexel*vec2(0.,-1.)).rgb + texture(uTex, vUv+uTexel*vec2(0.,1.)).rgb
         + texture(uTex, vUv).rgb*2.;
  gl_FragColor = vec4(c/6.*.75, 1.);
}
`;

const FINAL_FRAG = `
uniform sampler2D uTex; uniform sampler2D uBloom; uniform float uTime, uDim, uShade, uPortrait;
varying vec2 vUv;
float h12(vec2 p){ vec3 q = fract(vec3(p.xyx)*.1031); q += dot(q,q.yzx+33.33); return fract((q.x+q.y)*q.z); }
vec3 aces(vec3 x){ return clamp((x*(2.51*x+.03))/(x*(2.43*x+.59)+.14), 0., 1.); }
void main(){
  vec2 off = (vUv-.5)*.0009*dot(vUv-.5,vUv-.5)*4.;
  vec3 c = vec3(texture(uTex, vUv+off).r, texture(uTex, vUv).g, texture(uTex, vUv-off).b);
  c += texture(uBloom, vUv).rgb*.5;
  float side = uPortrait>.5 ? smoothstep(.04,.5,vUv.y) : smoothstep(.06,.52,vUv.x);
  c *= mix(1., mix(.42,1.,side), uShade);
  c *= 1.12*mix(1.,.42,uDim);
  c = aces(c);
  c = pow(c, vec3(1./2.2));
  vec2 v = vUv-.5;
  c *= 1.-dot(v,v)*.42;
  c += (h12(gl_FragCoord.xy+fract(uTime)*71.)-.5)/160.;
  gl_FragColor = vec4(c,1.);
}
`;

function buildHeroGeometry(detail, seedCount) {
  const geo = new IcosahedronGeometry(1, detail);
  const pos = geo.attributes.position;
  const tris = pos.count / 3;
  const seeds = [];
  const golden = Math.PI * (3 - Math.sqrt(5));
  for (let i = 0; i < seedCount; i++) {
    const y = 1 - (i + 0.5) / seedCount * 2;
    const r = Math.sqrt(1 - y * y);
    const a = golden * i;
    const v = new Vector3(Math.cos(a) * r, y, Math.sin(a) * r);
    v.x += (Math.random() - 0.5) * 0.24;
    v.y += (Math.random() - 0.5) * 0.24;
    v.z += (Math.random() - 0.5) * 0.24;
    seeds.push(v.normalize());
  }
  const warp = (p) => new Vector3(
    p.x + 0.055 * Math.sin(7.1 * p.y + 3 * p.z) + 0.022 * Math.sin(23 * p.z + 5 * p.y),
    p.y + 0.055 * Math.sin(8.3 * p.z + 2 * p.x) + 0.022 * Math.sin(27 * p.x + 3 * p.z),
    p.z + 0.055 * Math.sin(6.7 * p.x + 4 * p.y) + 0.022 * Math.sin(25 * p.y + 2 * p.x)
  );
  const idxA = new Uint16Array(tris);
  const idxB = new Uint16Array(tris);
  const sum = seeds.map(() => new Vector3());
  const count = new Array(seedCount).fill(0);
  const a = new Vector3(), b = new Vector3(), c = new Vector3(), m = new Vector3();
  for (let f = 0; f < tris; f++) {
    a.fromBufferAttribute(pos, f * 3); b.fromBufferAttribute(pos, f * 3 + 1); c.fromBufferAttribute(pos, f * 3 + 2);
    m.copy(a).add(b).add(c).normalize();
    const q = warp(m);
    let d1 = 1e9, d2 = 1e9, i1 = 0, i2 = 0;
    for (let i = 0; i < seedCount; i++) {
      const d = q.distanceToSquared(seeds[i]);
      if (d < d1) { d2 = d1; i2 = i1; d1 = d; i1 = i; }
      else if (d < d2) { d2 = d; i2 = i; }
    }
    idxA[f] = i1; idxB[f] = i2;
    sum[i1].add(m); count[i1]++;
  }
  const rands = seeds.map(() => [Math.random(), Math.random(), Math.random()]);
  const center = new Float32Array(pos.count * 3);
  const sa = new Float32Array(pos.count * 3);
  const sb = new Float32Array(pos.count * 3);
  const rnd = new Float32Array(pos.count * 3);
  for (let f = 0; f < tris; f++) {
    const i1 = idxA[f], i2 = idxB[f];
    const ct = sum[i1];
    const n = Math.max(1, count[i1]);
    for (let v = 0; v < 3; v++) {
      const o = (f * 3 + v) * 3;
      center[o] = ct.x / n; center[o + 1] = ct.y / n; center[o + 2] = ct.z / n;
      sa[o] = seeds[i1].x; sa[o + 1] = seeds[i1].y; sa[o + 2] = seeds[i1].z;
      sb[o] = seeds[i2].x; sb[o + 1] = seeds[i2].y; sb[o + 2] = seeds[i2].z;
      rnd[o] = rands[i1][0]; rnd[o + 1] = rands[i1][1]; rnd[o + 2] = rands[i1][2];
    }
  }
  geo.setAttribute("aCenter", new BufferAttribute(center, 3));
  geo.setAttribute("aSeedA", new BufferAttribute(sa, 3));
  geo.setAttribute("aSeedB", new BufferAttribute(sb, 3));
  geo.setAttribute("aRand", new BufferAttribute(rnd, 3));
  return geo;
}

function buildBergGeometry(seed) {
  const geo = new IcosahedronGeometry(1, 5);
  const pos = geo.attributes.position;
  const v = new Vector3();
  for (let i = 0; i < pos.count; i++) {
    v.fromBufferAttribute(pos, i);
    const n = Math.sin(v.x * 3.1 + seed) * Math.sin(v.y * 2.7 + seed * 2.3) * Math.sin(v.z * 3.7 + seed * 1.7);
    const n2 = Math.abs(Math.sin(v.x * 6.3 + v.z * 4.1 + seed * 3)) * Math.abs(Math.cos(v.y * 5.2 - v.x * 3.3 + seed));
    const peak = Math.pow(Math.max(0, v.y), 2) * (0.4 + 0.5 * Math.abs(Math.sin(v.x * 4 + seed) * Math.cos(v.z * 5 - seed)));
    v.multiplyScalar(0.82 + n * 0.38 + n2 * 0.26 + peak);
    if (v.y < -0.25) v.y = -0.25 + (v.y + 0.25) * 0.2;
    pos.setXYZ(i, v.x, v.y, v.z);
  }
  geo.computeVertexNormals();
  return geo;
}

function buildWaterGeometry(nx, nz) {
  const positions = new Float32Array((nx + 1) * (nz + 1) * 3);
  let p = 0;
  for (let j = 0; j <= nz; j++) {
    const z = 14 - 420 * Math.pow(j / nz, 2.3);
    for (let i = 0; i <= nx; i++) {
      const u = i / nx * 2 - 1;
      positions[p++] = Math.sign(u) * Math.pow(Math.abs(u), 1.8) * 420;
      positions[p++] = 0;
      positions[p++] = z;
    }
  }
  const index = [];
  for (let j = 0; j < nz; j++) {
    for (let i = 0; i < nx; i++) {
      const a = j * (nx + 1) + i, b = a + nx + 1;
      index.push(a, a + 1, b, b, a + 1, b + 1);
    }
  }
  const geo = new BufferGeometry();
  geo.setAttribute("position", new BufferAttribute(positions, 3));
  geo.setIndex(index);
  return geo;
}

let renderer = null;
try {
  renderer = new WebGLRenderer({ canvas, antialias: false, alpha: false, powerPreference: "high-performance" });
} catch (e) {
  renderer = null;
}

if (!renderer || !canvas) {
  root.classList.add("no-webgl", "hero-ready");
} else {
  init();
}

function init() {
  const scene = new Scene();
  const camera = new PerspectiveCamera(38, 1, 0.1, 900);
  const camBase = new Vector3(0, 0.6, 10);
  const camTarget = new Vector3(0, 2.0, 0);
  const uMoon = { value: MOON };

  const cubeTarget = new WebGLCubeRenderTarget(small ? 512 : 1024, {
    type: HalfFloatType, generateMipmaps: true, minFilter: LinearMipmapLinearFilter, magFilter: LinearFilter
  });
  const skyScene = new Scene();
  const skyMesh = new Mesh(new SphereGeometry(5, 48, 32), new ShaderMaterial({
    side: BackSide, depthWrite: false, uniforms: { uMoon },
    vertexShader: "varying vec3 vDir; void main(){ vDir = position; gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }",
    fragmentShader: SKY_FRAG
  }));
  skyScene.add(skyMesh);
  const cubeCam = new CubeCamera(0.1, 20, cubeTarget);
  const uSky = { value: cubeTarget.texture };
  const bakeSky = () => cubeCam.update(renderer, skyScene);
  bakeSky();

  const fullGeo = new BufferGeometry();
  fullGeo.setAttribute("position", new BufferAttribute(new Float32Array([-1, -1, 0, 3, -1, 0, -1, 3, 0]), 3));

  const bgMat = new ShaderMaterial({
    depthTest: false, depthWrite: false,
    uniforms: { uSky, uTime: { value: 0 }, uInvProj: { value: new Matrix4() }, uCamWorld: { value: new Matrix4() } },
    vertexShader: FULL_VERT, fragmentShader: BG_FRAG
  });
  const background = new Mesh(fullGeo, bgMat);
  background.frustumCulled = false;
  background.renderOrder = -10;
  scene.add(background);

  const waterMat = new ShaderMaterial({
    uniforms: {
      uSky, uRefl: { value: null }, uRes: { value: new Vector2(1, 1) }, uOrigin: { value: new Vector2(3, 0) },
      uTime: { value: 0 }, uFreeze: { value: 0 }, uFlash: { value: 0 }, uMoon
    },
    vertexShader: WATER_VERT, fragmentShader: WATER_FRAG
  });
  const water = new Mesh(buildWaterGeometry(small ? 140 : 260, small ? 130 : 220), waterMat);
  water.position.y = WATER_Y;
  water.frustumCulled = false;
  scene.add(water);

  const world = new Group();
  scene.add(world);

  const bergMat = new ShaderMaterial({
    uniforms: { uSky, uFlipY: { value: 1 }, uFlash: { value: 0 }, uMoon },
    vertexShader: BERG_VERT, fragmentShader: BERG_FRAG, side: DoubleSide
  });
  const bergShapes = [buildBergGeometry(1.3), buildBergGeometry(4.1), buildBergGeometry(7.7)];
  const bergs = [
    [-13, -17, 1.5, 0.75], [-19, -40, 4.2, 0.62], [-7.5, -33, 1.3, 0.8], [-34, -62, 7, 0.55], [-3, -58, 2.2, 0.7],
    [13, -27, 2.4, 0.9], [23, -44, 5, 0.7], [9, -75, 4.5, 0.6], [38, -72, 8, 0.66], [-58, -105, 12, 0.55],
    [62, -120, 13, 0.5], [17, -11, 0.7, 0.55], [-11.5, -6, 0.45, 0.5], [6.5, -19, 0.55, 0.45], [-5.5, -13, 0.35, 0.4]
  ];
  bergs.forEach(([x, z, s, sy], i) => {
    const m = new Mesh(bergShapes[i % 3], bergMat);
    m.position.set(x, WATER_Y + s * sy * 0.12, z);
    m.scale.set(s * 1.25, s * sy, s);
    m.rotation.y = i * 2.4;
    world.add(m);
  });

  const stage = new Group();
  world.add(stage);

  const heroMat = new ShaderMaterial({
    transparent: true, premultipliedAlpha: true, side: FrontSide, depthWrite: false,
    uniforms: {
      uSky, uTime: { value: 0 }, uFreeze: { value: 0 }, uFlash: { value: 0 }, uCrack: { value: 0 }, uShatter: { value: 0 },
      uRadius: { value: 1 }, uFlipY: { value: 1 }, uCenter: { value: new Vector3() },
      uImpact: { value: new Vector3(-0.3, 0.14, 0.94).normalize() }, uMoon
    },
    vertexShader: HERO_VERT, fragmentShader: HERO_FRAG
  });
  const hero = new Mesh(buildHeroGeometry(small ? 34 : 58, 86), heroMat);
  hero.renderOrder = 3;
  hero.frustumCulled = false;

  const COUNT = small ? 34 : 54;
  const base = new SphereGeometry(1, 64, 48);
  const dropGeo = new InstancedBufferGeometry();
  dropGeo.index = base.index;
  dropGeo.setAttribute("position", base.attributes.position);
  dropGeo.setAttribute("normal", base.attributes.normal);
  {
    const a1 = new Float32Array(COUNT * 4);
    const a2 = new Float32Array(COUNT * 4);
    for (let i = 0; i < COUNT; i++) {
      a1[i * 4] = (Math.random() * 2 - 1) * 4.6;
      a1[i * 4 + 1] = -3.5 + Math.random() * 6.2;
      a1[i * 4 + 2] = 0.12 + Math.random() * 0.14;
      a1[i * 4 + 3] = Math.random() * 1.8;
      const big = Math.random() < 0.16;
      a2[i * 4] = big ? 0.26 + Math.random() * 0.2 : 0.04 + Math.random() * 0.15;
      a2[i * 4 + 1] = Math.random() * 6.28;
      a2[i * 4 + 2] = 0.5 + Math.random() * 0.9;
      a2[i * 4 + 3] = Math.random();
    }
    dropGeo.setAttribute("aA", new InstancedBufferAttribute(a1, 4));
    dropGeo.setAttribute("aB", new InstancedBufferAttribute(a2, 4));
    dropGeo.instanceCount = COUNT;
  }
  const dropMat = new ShaderMaterial({
    transparent: true, premultipliedAlpha: true, depthWrite: false,
    uniforms: {
      uSky, uBT: { value: 0 }, uTime: { value: 0 }, uFreeze: { value: 0 }, uShatter: { value: 0 }, uFlash: { value: 0 },
      uH: { value: 6.2 }, uWaterY: { value: WATER_Y }, uSpread: { value: 3 }, uSize: { value: 1 }, uFlipY: { value: 1 }, uMoon
    },
    vertexShader: DROP_VERT, fragmentShader: DROP_FRAG
  });
  const drops = new Mesh(dropGeo, dropMat);
  drops.frustumCulled = false;
  drops.renderOrder = 2;

  stage.add(drops);
  stage.add(hero);

  const sceneRT = new WebGLRenderTarget(2, 2, { type: HalfFloatType, samples: 4 });
  const reflRT = new WebGLRenderTarget(2, 2, { type: HalfFloatType });
  const bloom = Array.from({ length: 5 }, () => new WebGLRenderTarget(2, 2, { type: HalfFloatType, depthBuffer: false }));
  waterMat.uniforms.uRefl.value = reflRT.texture;

  const post = new Scene();
  const postMesh = new Mesh(fullGeo, null);
  postMesh.frustumCulled = false;
  post.add(postMesh);
  const passMat = (fragmentShader, uniforms, extra) => new ShaderMaterial({
    depthTest: false, depthWrite: false, vertexShader: FULL_VERT, fragmentShader, uniforms, ...extra
  });
  const downMat = passMat(DOWN_FRAG, { uTex: { value: null }, uTexel: { value: new Vector2() }, uThresh: { value: 0 } });
  const upMat = passMat(UP_FRAG, { uTex: { value: null }, uTexel: { value: new Vector2() } }, { transparent: true, blending: AdditiveBlending });
  const finalMat = passMat(FINAL_FRAG, {
    uTex: { value: sceneRT.texture }, uBloom: { value: bloom[0].texture }, uTime: { value: 0 },
    uDim: { value: 0 }, uShade: { value: 0 }, uPortrait: { value: 0 }
  });
  const pass = (mat, target) => {
    postMesh.material = mat;
    renderer.setRenderTarget(target);
    renderer.render(post, camera);
  };

  let W = 1, H = 1, portrait = false, heroR = 1.6, heroX = 2.6, heroY = 2.25, quality = 1;
  function layout() {
    W = canvas.clientWidth || window.innerWidth;
    H = canvas.clientHeight || window.innerHeight;
    const wanted = Math.min(2, Math.max(1.5, window.devicePixelRatio || 1));
    const cap = Math.sqrt((small ? 2.4e6 : 8.3e6) / (W * H));
    const dpr = Math.max(0.6, Math.min(wanted, cap) * quality);
    renderer.setPixelRatio(dpr);
    renderer.setSize(W, H, false);
    const rw = Math.max(2, Math.floor(W * dpr)), rh = Math.max(2, Math.floor(H * dpr));
    const samples = rw * rh < 3e6 ? 4 : 2;
    if (sceneRT.samples !== samples) { sceneRT.dispose(); sceneRT.samples = samples; }
    sceneRT.setSize(rw, rh);
    reflRT.setSize(Math.max(2, rw >> 1), Math.max(2, rh >> 1));
    bloom.forEach((t, i) => t.setSize(Math.max(2, rw >> (i + 1)), Math.max(2, rh >> (i + 1))));
    waterMat.uniforms.uRes.value.set(rw, rh);

    camera.aspect = W / H;
    portrait = camera.aspect < 0.95;
    const visH = 2 * Math.tan((camera.fov * Math.PI) / 360) * 10;
    const visW = visH * camera.aspect;
    if (portrait) {
      heroR = Math.min(1.15, visW * 0.3);
      heroX = 0; heroY = 3.15;
    } else {
      heroR = Math.min(1.9, visH * 0.27, visW * 0.17);
      heroX = visW * 0.215; heroY = 2.2;
    }
    dropMat.uniforms.uSpread.value = portrait ? visW * 0.46 : visW * 0.2;
    dropMat.uniforms.uSize.value = portrait ? 0.55 : 1;
    dropMat.uniforms.uH.value = portrait ? 5.0 : 6.2;
    stage.position.set(heroX, 0, 0);
    waterMat.uniforms.uOrigin.value.set(heroX, 0);
    finalMat.uniforms.uPortrait.value = portrait ? 1 : 0;
    camera.updateProjectionMatrix();
    dirty = true;
  }
  let dirty = true;
  layout();
  window.addEventListener("resize", layout);
  canvas.addEventListener("webglcontextrestored", () => { bakeSky(); dirty = true; });

  let progress = 0, progressS = 0, beyond = 0;
  function readProgress() {
    const r = pin.getBoundingClientRect();
    const total = Math.max(1, r.height - window.innerHeight);
    progress = clamp(-r.top / total);
    beyond = smooth(0.78, 1.18, -r.top / total);
    dirty = true;
  }
  readProgress();
  progressS = progress;
  window.addEventListener("scroll", readProgress, { passive: true });

  let px = 0, py = 0, pxS = 0, pyS = 0;
  window.addEventListener("pointermove", (e) => {
    px = (e.clientX / window.innerWidth) * 2 - 1;
    py = (e.clientY / window.innerHeight) * 2 - 1;
  }, { passive: true });

  const slogan = document.getElementById("heroCopy");
  const cue = document.getElementById("scrollCue");
  let textShown = false, introDone = false;

  const skipIntro = reduced || window.scrollY > 40;
  let last = performance.now(), simTime = skipIntro ? T_FREEZE + 3 : 0;
  let prevP = progress, shake = 0, shade = 0, dimS = beyond, frames = 0, slow = 0, odd = false;
  const clearColor = new Color(0, 0, 0);

  function renderMirror(centerY) {
    world.scale.y = -1;
    world.position.y = 2 * WATER_Y;
    heroMat.uniforms.uFlipY.value = dropMat.uniforms.uFlipY.value = bergMat.uniforms.uFlipY.value = -1;
    heroMat.uniforms.uCenter.value.y = 2 * WATER_Y - centerY;
    background.visible = false;
    water.visible = false;
    renderer.setClearColor(clearColor, 0);
    renderer.setRenderTarget(reflRT);
    renderer.clear();
    renderer.render(scene, camera);
    world.scale.y = 1;
    world.position.y = 0;
    heroMat.uniforms.uFlipY.value = dropMat.uniforms.uFlipY.value = bergMat.uniforms.uFlipY.value = 1;
    heroMat.uniforms.uCenter.value.y = centerY;
    background.visible = true;
    water.visible = true;
  }

  function frame(now) {
    requestAnimationFrame(frame);
    const dt = Math.min(0.05, (now - last) / 1000);
    odd = !odd;
    if (beyond >= 0.999 && odd) return;
    const raw = (now - last) / 1000;
    last = now;
    simTime += dt;
    const t = simTime;
    const clock = reduced ? 4 : now / 1000;

    const bt = Math.min(t, T_FREEZE);
    const freeze = easeOut3(clamp((t - T_FREEZE) / T_FREEZE_LEN));
    const flash = t > T_FREEZE ? Math.exp(-(t - T_FREEZE) * 5.5) : 0;

    if (!textShown && t >= T_TEXT) { textShown = true; revealText(); }
    if (!introDone && t >= T_TEXT + 1.2) { introDone = true; root.classList.add("hero-intro-done"); dirty = true; }

    progressS += (progress - progressS) * Math.min(1, dt * 7);
    if (Math.abs(progress - progressS) < 0.0004) progressS = progress;
    dimS += (beyond - dimS) * Math.min(1, dt * 8);
    if (reduced && !dirty && progressS === progress && introDone) return;
    dirty = false;

    const p = introDone || skipIntro ? progressS : 0;
    const crack = smooth(0.0, 0.44, p);
    const shatter = smooth(0.44, 0.88, p);
    shake += (Math.abs(progress - prevP) * 60 - shake) * 0.2; prevP = progress;
    const stress = reduced ? 0 : crack * (1 - shatter) * clamp(shake, 0, 1);

    const rise = easeOut3(clamp((t - 0.45) / 2.5));
    const born = Math.max(0.001, easeOut5(clamp((t - 0.45) / 1.1)));
    const wobble = t < T_FREEZE ? 1 + Math.sin(t * 6.3) * 0.035 * (1 - rise * 0.6) : 1;
    const bob = t > T_FREEZE && !reduced ? Math.sin(clock * 0.8) * 0.035 : 0;
    const y = WATER_Y + (heroY - WATER_Y) * rise + bob;
    const sc = heroR * born * (1 + flash * 0.05) * (1 + crack * 0.05 * (1 - shatter));
    hero.position.set((Math.random() - 0.5) * stress * 0.05, y + (Math.random() - 0.5) * stress * 0.05, 0);
    hero.scale.set(sc / wobble, sc * wobble, sc / wobble);
    hero.rotation.y = pxS * 0.18;
    hero.rotation.x = pyS * 0.1;
    hero.visible = shatter < 0.999;
    drops.visible = shatter < 0.999;

    const shattering = shatter > 0;
    const wantSide = shattering ? DoubleSide : FrontSide;
    if (heroMat.side !== wantSide) { heroMat.side = wantSide; heroMat.needsUpdate = true; }
    heroMat.depthWrite = !shattering && freeze > 0.5;
    dropMat.depthWrite = freeze > 0.5;

    const hu = heroMat.uniforms;
    hu.uTime.value = clock; hu.uFreeze.value = freeze; hu.uFlash.value = flash;
    hu.uCrack.value = crack; hu.uShatter.value = shatter; hu.uRadius.value = sc;
    hu.uCenter.value.set(heroX + hero.position.x, hero.position.y, 0);
    const du = dropMat.uniforms;
    du.uBT.value = bt; du.uTime.value = clock; du.uFreeze.value = freeze; du.uFlash.value = flash; du.uShatter.value = shatter;
    const wu = waterMat.uniforms;
    wu.uTime.value = t < T_FREEZE ? t : T_FREEZE; wu.uFreeze.value = freeze; wu.uFlash.value = flash;
    bergMat.uniforms.uFlash.value = flash;
    bgMat.uniforms.uTime.value = clock;

    pxS += (px - pxS) * 0.05; pyS += (py - pyS) * 0.05;
    const push = smooth(0.1, 0.9, p);
    camera.position.set(camBase.x + pxS * 0.35, camBase.y - pyS * 0.15 - push * 0.2, camBase.z - push * 1.9 + (Math.random() - 0.5) * stress * 0.05);
    camera.lookAt(camTarget.x + pxS * 0.1, camTarget.y + push * 0.2, camTarget.z);
    camera.updateMatrixWorld();
    bgMat.uniforms.uInvProj.value.copy(camera.projectionMatrixInverse);
    bgMat.uniforms.uCamWorld.value.copy(camera.matrixWorld);

    const textOut = smooth(0.08, 0.5, p);
    if (slogan) {
      slogan.style.opacity = String(1 - textOut);
      slogan.style.transform = `translate3d(${(-textOut * 90).toFixed(1)}px,0,0)`;
      slogan.style.filter = textOut > 0.01 ? `blur(${(textOut * 10).toFixed(1)}px)` : "";
      slogan.style.visibility = textOut >= 0.999 ? "hidden" : "";
    }
    if (cue) {
      const o = introDone ? 1 - smooth(0.0, 0.05, progress) : 0;
      cue.style.opacity = String(o);
      cue.style.visibility = o < 0.02 ? "hidden" : "";
    }

    renderMirror(hero.position.y);
    renderer.setRenderTarget(sceneRT);
    renderer.clear();
    renderer.render(scene, camera);

    let src = sceneRT;
    bloom.forEach((target, i) => {
      downMat.uniforms.uTex.value = src.texture;
      downMat.uniforms.uTexel.value.set(1 / src.width, 1 / src.height);
      downMat.uniforms.uThresh.value = i === 0 ? 0.85 : 0;
      pass(downMat, target);
      src = target;
    });
    renderer.autoClear = false;
    for (let i = bloom.length - 1; i > 0; i--) {
      upMat.uniforms.uTex.value = bloom[i].texture;
      upMat.uniforms.uTexel.value.set(1 / bloom[i].width, 1 / bloom[i].height);
      pass(upMat, bloom[i - 1]);
    }
    renderer.autoClear = true;

    shade += ((textShown ? 1 - textOut : 0) - shade) * Math.min(1, dt * 4);
    finalMat.uniforms.uTime.value = clock;
    finalMat.uniforms.uShade.value = shade;
    finalMat.uniforms.uDim.value = dimS;
    pass(finalMat, null);

    if (!reduced && beyond < 0.999 && t > 1.5 && document.visibilityState === "visible") {
      frames++;
      if (raw > 0.028 && raw < 0.25) slow++;
      if (frames >= 60) {
        if (slow > 36 && quality > 0.45) { quality *= 0.8; layout(); }
        frames = 0; slow = 0;
      }
    }
  }

  renderer.setRenderTarget(sceneRT);
  heroMat.side = DoubleSide;
  renderer.compile(scene, camera);
  heroMat.side = FrontSide;
  heroMat.needsUpdate = true;
  renderer.compile(scene, camera);
  renderer.setRenderTarget(null);

  requestAnimationFrame((n) => { last = n; frame(n); });
  if (skipIntro) { revealText(); root.classList.add("hero-intro-done"); }
}
