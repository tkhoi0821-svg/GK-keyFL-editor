/* GK KeyFL Editor - đường dựng hình siêu thực (FX) cho chế độ GPU. Được include trong gk_gpu.h (dùng chung biến cảnh).
 * Chuỗi: vẽ trước (độ sâu + pháp tuyến) -> AO + bóng tiếp xúc -> PBR/HDR (SH9 + IBL + bóng mềm PCSS) -> SSR -> gom mẫu theo thời gian
 *        -> phơi sáng tự động -> bloom -> tia sáng mặt trời -> ACES + look + dither. Nếu thiếu tính năng GL thì tự về đường GPU thường (GK_FX=0 để tắt). */
/* ---------------- GLSL của đường FX (viết thẳng, không cần thoát ký tự) ---------------- */
#define GLSL(...) #__VA_ARGS__
#define FXC_COMMON GLSL( \
uniform vec3 uEye,uR,uU,uF; uniform vec4 uProj; uniform vec2 uSz; uniform int uWater; uniform float uTime; \
vec3 waterN(vec3 p,float t,float fp,out float lv){ vec2 g=vec2(0.0); lv=0.0; for(int i=0;i<6;i++){ float a=float(i)*2.3999632+0.4; vec2 d=vec2(cos(a),sin(a)); float k=1.1*pow(1.5,float(i)); float amp=0.030/(1.0+0.8*float(i)); float ph=dot(d,p.xz)*k+t*sqrt(9.81*k)*0.6+float(i)*1.7; float w=1.0-smoothstep(0.10*6.2831853/k,0.5*6.2831853/k,fp); g+=d*(amp*k*cos(ph)*w); lv+=0.5*amp*k*amp*k*(1.0-w*w); } for(int i=0;i<3;i++){ float a=float(i)*2.3999632+0.9; vec2 d=vec2(cos(a),sin(a)); float k=11.0+float(i)*7.3; float ph=dot(d,p.xz)*k+t*sqrt(9.81*k)*0.6+float(i)*2.9; float w=1.0-smoothstep(0.10*6.2831853/k,0.5*6.2831853/k,fp); g+=d*(0.0030*k*cos(ph)*w); lv+=0.5*0.0030*k*0.0030*k*(1.0-w*w); } return normalize(vec3(-g.x,1.0,-g.y)); } \
float zlin(float d){ const float n=0.1,f=5000.0; float zn=d*2.0-1.0; return 2.0*f*n/((f+n)-zn*(f-n)); } \
vec3 vpos(vec2 fc,float d){ float z=zlin(d); vec2 ndc=fc/uSz*2.0-1.0; return vec3((ndc.x-uProj.z)*z/uProj.x, -(ndc.y-uProj.w)*z/uProj.y, z); } \
vec2 pj(vec3 v){ vec2 ndc=vec2(v.x*uProj.x/v.z+uProj.z, -v.y*uProj.y/v.z+uProj.w); return (ndc*0.5+0.5)*uSz; } \
vec3 w2v(vec3 w){ return vec3(dot(w,uR),dot(w,uU),dot(w,uF)); } \
vec3 v2w(vec3 v){ return uR*v.x+uU*v.y+uF*v.z; } \
float ign(vec2 p){ return fract(52.9829189*fract(dot(p,vec2(0.06711056,0.00583715)))); } \
vec3 octd(vec2 e){ vec3 n=vec3(e.xy,1.0-abs(e.x)-abs(e.y)); if(n.z<0.0){ n.xy=(1.0-abs(n.yx))*vec2(n.x>=0.0?1.0:-1.0,n.y>=0.0?1.0:-1.0); } return normalize(n); } \
vec2 octe(vec3 n){ n/=abs(n.x)+abs(n.y)+abs(n.z); vec2 e=n.xy; if(n.z<0.0){ e=(1.0-abs(n.yx))*vec2(n.x>=0.0?1.0:-1.0,n.y>=0.0?1.0:-1.0); } return e; } \
vec2 envuv(vec3 d){ return vec2(atan(d.z,d.x)*0.15915494+0.5, acos(clamp(d.y,-1.0,1.0))*0.31830989); } \
vec3 dec(vec4 s){ if(s.a<=0.0) return vec3(0.0); vec3 c=s.rgb/s.a; float m=max(c.r,max(c.g,c.b)); return c/max(1.0-m,1e-3)*s.a; } )

/* lượt vẽ trước: chỉ ghi độ sâu + pháp tuyến (mã hoá octahedral, view-space) + độ nhám */
static const char *FS_PRE = GLSL_HEAD FXC_COMMON GLSL(
in vec3 wp; in vec3 wn; in vec2 uv; in float vz;
layout(location=2) out vec4 oN;
uniform float uSpec; uniform int uHasTex,uCut; uniform sampler2D uTex;
void main(){
  if(uHasTex==1){ vec4 t=texture(uTex,vec2(uv.x,1.0-uv.y)); if(uCut==1&&t.a<0.5) discard; }
  vec3 N; if(dot(wn,wn)<1e-12) N=normalize(cross(dFdx(wp),dFdy(wp))); else N=normalize(wn);
  float rr=clamp(1.0-uSpec*0.9,0.06,1.0); if(uWater==1){ float lv; N=waterN(wp,uTime,vz/(uProj.x*uSz.x*0.5),lv); rr=clamp(sqrt(0.0025+lv),0.05,0.6); }
  if(dot(N,uEye-wp)<0.0) N=-N;
  oN=vec4(octe(w2v(N))*0.5+0.5, rr, 1.0);
});

/* ambient occlusion theo đường chân trời (xoay ngẫu nhiên từng điểm ảnh, đổi theo khung để hội tụ) + bóng tiếp xúc hướng về mặt trời */
static const char *FS_AO = GLSL_HEAD FXC_COMMON GLSL(
out vec4 o; uniform sampler2D uDep,uNrm; uniform vec3 uLd; uniform float uRad,uFrame; uniform int uDirs,uSteps,uCS;
void main(){
  ivec2 ip=ivec2(gl_FragCoord.xy); float d=texelFetch(uDep,ip,0).r;
  if(d>=1.0){ o=vec4(1.0,1.0,0.0,1.0); return; }
  vec3 P=vpos(gl_FragCoord.xy,d); vec4 nr=texelFetch(uNrm,ip,0);
  vec3 N=octd((nr.rg/max(nr.a,1e-3))*2.0-1.0);
  vec2 fj=gl_FragCoord.xy+vec2(uFrame*17.0,uFrame*31.0);
  float n0=ign(fj); float rpx=clamp(uRad*uProj.x*0.5*uSz.x/P.z,2.0,uSz.x*0.12);
  float occ=0.0;
  for(int i=0;i<uDirs;i++){
    float ang=(float(i)+n0)*(6.2831853/float(uDirs)); vec2 dir=vec2(cos(ang),sin(ang)); float hm=0.0;
    for(int s=0;s<uSteps;s++){
      float t=(float(s)+0.25+0.75*ign(fj*1.7+float(s)*13.1+float(i)*7.7))/float(uSteps);
      vec2 fc=gl_FragCoord.xy+dir*(rpx*t*t+1.0);
      if(fc.x<0.0||fc.y<0.0||fc.x>=uSz.x||fc.y>=uSz.y) continue;
      float ds=texelFetch(uDep,ivec2(fc),0).r; if(ds>=1.0) continue;
      vec3 dv=vpos(fc,ds)-P; float len=length(dv); if(len<1e-4) continue;
      float at=1.0-clamp(len/uRad,0.0,1.0); hm=max(hm,dot(dv/len,N)*at*at);
    }
    occ+=max(hm-0.04,0.0);
  }
  float vis=pow(clamp(1.0-occ/float(uDirs)*1.3,0.0,1.0),1.35);
  float cs=1.0;
  if(uCS==1){
    vec3 Lv=w2v(uLd); float len=uRad*1.3; float hit=0.0; vec3 P0=P+N*(0.004*P.z+0.01);
    for(int s=1;s<=12;s++){
      float t=(float(s)-0.5+ign(fj*2.3+float(s)))/12.0; vec3 Q=P0+Lv*len*t*t;
      if(Q.z<0.1) break; vec2 fc=pj(Q); if(fc.x<0.0||fc.y<0.0||fc.x>=uSz.x||fc.y>=uSz.y) break;
      float ds=texelFetch(uDep,ivec2(fc),0).r; if(ds>=1.0) continue;
      float dz=Q.z-zlin(ds); if(dz>0.01+0.004*Q.z && dz<len*0.5) hit=max(hit,1.0-t*0.6);
    }
    cs=1.0-0.85*hit;
  }
  o=vec4(vis,cs,0.0,1.0);
});

static const char *FS_AOB = GLSL_HEAD FXC_COMMON GLSL(
out vec4 o; uniform sampler2D uIn,uDep; uniform vec2 uDir;
void main(){
  ivec2 ip=ivec2(gl_FragCoord.xy); float dc=texelFetch(uDep,ip,0).r; vec4 c0=texelFetch(uIn,ip,0);
  if(dc>=1.0){ o=c0; return; }
  float zc=zlin(dc); vec2 acc=vec2(0.0); float ws=0.0;
  for(int k=-4;k<=4;k++){
    ivec2 q=ip+ivec2(uDir*float(k)); if(q.x<0||q.y<0||q.x>=int(uSz.x)||q.y>=int(uSz.y)) continue;
    float dq=texelFetch(uDep,q,0).r; if(dq>=1.0) continue;
    float w=exp(-float(k*k)/10.0)*exp(-abs(zlin(dq)-zc)/(0.03*zc+0.03));
    acc+=texelFetch(uIn,q,0).rg*w; ws+=w;
  }
  o=vec4(acc/max(ws,1e-4),0.0,1.0);
});

/* phần dùng chung cho lượt PBR và lượt nước: bóng mềm PCSS, SH9, BRDF GGX, nhiễu */
#define FXC_LIGHT GLSL( \
uniform vec3 uLd,uSH[9]; uniform sampler2D uSm; uniform int uSmOn; uniform vec3 uSmC,uSmRt,uSmUp; uniform float uSmK,uSmR; \
const float PI=3.14159265; const float SOFT=0.016; \
void vog(int i,int n,float ph,out vec2 d){ float r=sqrt((float(i)+0.5)/float(n)); float t=float(i)*2.39996323+ph; d=r*vec2(cos(t),sin(t)); } \
float shadowPCSS(vec3 P,float nl){ \
  if(uSmOn==0) return 1.0; \
  vec3 d=P-uSmC; float u=dot(d,uSmRt)*uSmK+GSMS*0.5, v=dot(d,uSmUp)*uSmK+GSMS*0.5, dl=dot(d,uLd); \
  if(u<6.0||v<6.0||u>=GSMS-6.0||v>=GSMS-6.0) return 1.0; \
  float bias=0.012+0.05*(1.0-nl)+2.0/uSmK; float rot=ign(gl_FragCoord.xy)*6.2831853; \
  float sr=clamp(uSmK*0.3,3.0,36.0); sr=min(sr,min(min(u,v),min(GSMS-u,GSMS-v))-3.0); \
  float zb=0.0, nb=0.0; \
  for(int i=0;i<12;i++){ vec2 o; vog(i,12,rot,o); float z=texelFetch(uSm,ivec2(u+o.x*sr,v+o.y*sr),0).r; \
    if(z<0.99999){ float oz=(0.5-z)*2.0*uSmR; if(oz>dl+bias){ zb+=oz; nb+=1.0; } } } \
  if(nb<0.5) return 1.0; \
  zb/=nb; float pen=clamp((zb-dl)*SOFT*uSmK,1.2,sr); float lit=0.0; \
  for(int i=0;i<20;i++){ vec2 o; vog(i,20,rot+1.7,o); float z=texelFetch(uSm,ivec2(u+o.x*pen,v+o.y*pen),0).r; float oz=(0.5-z)*2.0*uSmR; lit+=(z>=0.99999||oz<=dl+bias)?1.0:0.0; } \
  float f=lit/20.0; return f*f*(3.0-2.0*f); } \
float h13(vec3 p){ p=fract(p*0.1031); p+=dot(p,p.yzx+33.33); return fract((p.x+p.y)*p.z); } \
float vnoise(vec3 p){ vec3 i=floor(p), f=fract(p); f=f*f*(3.0-2.0*f); \
  return mix(mix(mix(h13(i),h13(i+vec3(1,0,0)),f.x),mix(h13(i+vec3(0,1,0)),h13(i+vec3(1,1,0)),f.x),f.y), \
             mix(mix(h13(i+vec3(0,0,1)),h13(i+vec3(1,0,1)),f.x),mix(h13(i+vec3(0,1,1)),h13(i+vec3(1,1,1)),f.x),f.y),f.z); } \
vec3 shEval(vec3 n){ return uSH[0]*0.282095+uSH[1]*(0.488603*n.y)+uSH[2]*(0.488603*n.z)+uSH[3]*(0.488603*n.x)+uSH[4]*(1.092548*n.x*n.y)+uSH[5]*(1.092548*n.y*n.z)+uSH[6]*(0.315392*(3.0*n.z*n.z-1.0))+uSH[7]*(1.092548*n.x*n.z)+uSH[8]*(0.546274*(n.x*n.x-n.y*n.y)); } \
vec3 fres(vec3 F0,float c){ float f=pow(clamp(1.0-c,0.0,1.0),5.0); return F0+(vec3(1.0)-F0)*f; } \
float ggxD(float nh,float a){ float a2=a*a, d=nh*nh*(a2-1.0)+1.0; return a2/(PI*d*d); } \
float smithG(float nl,float nv,float a){ float k=a*0.5; return (nl/(nl*(1.0-k)+k))*(nv/(nv*(1.0-k)+k)); } \
vec3 specBRDF(vec3 N,vec3 V,vec3 l,vec3 F0,float a){ float nl=max(dot(N,l),1e-3), nv=max(dot(N,V),1e-3); vec3 h=normalize(l+V); float nh=max(dot(N,h),0.0), vh=max(dot(V,h),0.0); return fres(F0,vh)*(ggxD(nh,a)*smithG(nl,nv,a)/(4.0*nl*nv)); } \
float tnz(vec3 p){ return vnoise(p)*0.5+vnoise(p*2.03+7.1)*0.3+vnoise(p*4.1+3.7)*0.2; } \
vec3 rockCol(vec3 p,float n2,float n3){ float strata=0.5+0.5*sin(p.y*5.5+n2*3.0+n3*1.5); vec3 c=mix(vec3(0.17,0.16,0.155),vec3(0.30,0.27,0.24),strata*0.55+0.25*n3)*(0.85+0.3*n2); float crack=1.0-abs(2.0*vnoise(p*2.6+9.0)-1.0); return c*(1.0-0.45*smoothstep(0.82,0.97,crack)); } \
uniform float uCloud,uFogH,uMist; \
float cloudSh(vec3 p){ if(uCloud<=0.02) return 1.0; vec2 q=p.xz*0.02+vec2(uTime*0.45,uTime*0.15); float n=vnoise(vec3(q,0.0))*0.55+vnoise(vec3(q*2.1,3.7))*0.30+vnoise(vec3(q*4.4,7.1))*0.15; float thr=1.0-uCloud*0.85; return 1.0-0.45*smoothstep(thr-0.10,thr+0.12,n); } \
vec3 fogMix(vec3 col,vec3 P,float zv,vec3 sunc,float inten,vec3 fogc,float fs,float fw){ \
  float dist=max(zv-fs,0.0); float y0=uEye.y, y1=P.y, dy=y1-y0, k=0.07; float e0=exp(-k*(y0-uFogH)), e1=exp(-k*(y1-uFogH)); float avg=abs(dy*k)<1e-3?e0:(e0-e1)/(k*dy); avg=clamp(avg,0.2,2.5); \
  float k2=0.9, m0=exp(-k2*(max(y0,uFogH-0.3)-uFogH)), m1=exp(-k2*(max(y1,uFogH-0.3)-uFogH)); float mav=abs(dy*k2)<1e-3?m0:clamp((m0-m1)/(k2*dy),0.0,1.5); \
  float f=1.0-exp(-dist*(2.2/fw)*(avg+uMist*2.2*mav)); f=min(f,0.92); vec3 vd=normalize(P-uEye); \
  vec3 fc=fogc+sunc*inten*0.18*pow(max(dot(vd,uLd),0.0),5.0); return mix(col,fc,f); } )

/* lượt chính: PBR (GGX + Smith + Fresnel), ánh sáng bầu trời SH9 + phản chiếu môi trường, bóng mềm PCSS, AO chỉ áp lên ánh sáng gián tiếp;
 * vật liệu địa hình (uMode=3) và lá cây (uMode=2) tính theo từng điểm ảnh */
static const char *FS_PBR = GLSL_HEAD FXC_COMMON "const float GSMS=" SMS_F ";\n" FXC_LIGHT GLSL(
in vec3 wp; in vec3 wn; in vec2 uv; in float vz;
layout(location=0) out vec4 oC; layout(location=1) out int oId;
uniform vec3 uCol,uSunC,uFogC,uTerr;
uniform float uSpec,uEmit,uInten,uAmb,uFogS,uFogW,uEnvK,uMetal;
uniform int uId,uPlane,uHasTex,uCut,uSpecOn,uFog,uNPL,uHasNrm,uNPS,uAOon,uMode,uIdOnly;
uniform sampler2D uTex,uNrm,uPS,uEnv,uAO;
uniform vec4 uPLp[8],uPLc[8];
const vec3 FF[6]=vec3[6](vec3(1,0,0),vec3(-1,0,0),vec3(0,1,0),vec3(0,-1,0),vec3(0,0,1),vec3(0,0,-1));
const vec3 FR[6]=vec3[6](vec3(0,0,1),vec3(0,0,1),vec3(1,0,0),vec3(1,0,0),vec3(1,0,0),vec3(1,0,0));
const vec3 FU[6]=vec3[6](vec3(0,1,0),vec3(0,1,0),vec3(0,0,1),vec3(0,0,1),vec3(0,1,0),vec3(0,1,0));
float pointShadow(int q,vec3 P,float nd){ vec3 v=P-uPLp[q].xyz; vec3 a=abs(v); int f=a.x>=a.y&&a.x>=a.z?(v.x>0.0?0:1):a.y>=a.z?(v.y>0.0?2:3):(v.z>0.0?4:5);
  float z=dot(v,FF[f]); vec2 uv2=vec2(dot(v,FR[f]),dot(v,FU[f]))/z*(508.0/512.0)*0.5+0.5; ivec2 c=ivec2(uv2*512.0), o=ivec2(f*512,q*512);
  float d=length(v)/uPLp[q].w, bias=(0.012+0.04*(1.0-nd)+length(v)*0.006)/uPLp[q].w, lit=0.0;
  for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++) lit+=d-bias<=texelFetch(uPS,o+clamp(c+ivec2(i,j),ivec2(0),ivec2(511)),0).r?1.0:0.0;
  return lit/9.0; }
void main(){
  if(uIdOnly==1){ oC=vec4(0.0); oId=uId; return; }
  vec3 base=uCol; float cutm=0.0; float trough=-1.0;
  if(uHasTex==1){ vec4 t=texture(uTex,vec2(uv.x,1.0-uv.y)); if(uCut==1&&t.a<0.5) discard; base*=t.rgb*t.rgb; cutm=uCut==1?1.0:0.0; }
  vec3 N; if(dot(wn,wn)<1e-12) N=normalize(cross(dFdx(wp),dFdy(wp))); else N=normalize(wn);
  vec3 V=normalize(uEye-wp); if(dot(N,V)<0.0) N=-N;
  vec3 Ng=N;
  if(uHasNrm==1){ vec3 p1=dFdx(wp), p2=dFdy(wp); vec2 u1=dFdx(uv), u2=dFdy(uv); vec3 a=cross(p2,N), b=cross(N,p1); float s=sign(dot(p1,a));
    vec3 T=(a*u1.x+b*u2.x)*s, B=(a*u1.y+b*u2.y)*s; float m=max(dot(T,T),dot(B,B));
    if(m>1e-20){ vec3 t=texture(uNrm,vec2(uv.x,1.0-uv.y)).xyz*2.0-1.0; float k=inversesqrt(m); N=normalize(T*k*t.x+B*k*t.y+N*t.z); } }
  if(uMode==3){   /* địa hình: vật liệu liên tục theo độ cao / độ dốc / nhiễu, không còn tô theo từng tam giác */
    float hn=(wp.y-uTerr.x)/uTerr.y, wl=(uTerr.z-uTerr.x)/uTerr.y, fade=1.0-smoothstep(35.0,110.0,vz);
    float n1=tnz(wp*0.12), n2=tnz(wp*0.55+11.3), n3=vnoise(wp*3.2+5.0);
    float slope=1.0-clamp(Ng.y,0.0,1.0);
    float wRock=clamp(smoothstep(0.30,0.52,slope+(n2-0.5)*0.12)+smoothstep(0.66,0.92,hn)*0.5*smoothstep(0.12,0.32,slope),0.0,1.0);
    float wSnow=smoothstep(0.74,0.86,hn+(n1-0.5)*0.10)*(1.0-clamp(wRock*0.85,0.0,1.0));
    float wSand=(1.0-smoothstep(wl+0.015,wl+0.075+n1*0.035,hn))*(1.0-wRock*0.8);
    float wDirt=clamp(smoothstep(0.62,0.80,n1)*0.8+smoothstep(0.16,0.30,slope)*0.6,0.0,1.0)*(1.0-wRock)*(1.0-wSand);
    vec3 grass=mix(vec3(0.075,0.150,0.030),vec3(0.14,0.24,0.045),smoothstep(0.3,0.7,n2)); grass=mix(grass,vec3(0.24,0.21,0.08),smoothstep(0.55,0.85,n1*0.6+hn*0.5)*0.55); grass*=0.8+0.4*n3;
    vec3 cSand=vec3(0.42,0.34,0.20)*(0.88+0.24*n3), cDirt=vec3(0.17,0.11,0.065)*(0.8+0.4*n2);
    vec3 cRock=rockCol(wp,n2,n3);
    vec3 alb=mix(grass,cDirt,wDirt); alb=mix(alb,cSand,wSand); alb=mix(alb,cRock,wRock); alb=mix(alb,vec3(0.78,0.82,0.88),wSnow);
    float wet=1.0-smoothstep(wl-0.01,wl+0.03,hn); alb*=mix(1.0,0.5,wet); base=alb;
    trough=mix(0.92,0.7,wRock); trough=mix(trough,0.45,wSnow); trough=mix(trough,0.85,wSand); trough=mix(trough,0.35,wet);
    if(fade>0.0){ float amp=mix(0.10,0.28,wRock)*fade, e=0.04; float h0=tnz(wp*1.4), hx=tnz((wp+vec3(e,0.0,0.0))*1.4), hz=tnz((wp+vec3(0.0,0.0,e))*1.4);
      vec3 g=vec3(hx-h0,0.0,hz-h0)/e; g-=N*dot(g,N); N=normalize(N-g*amp); }
  }
  if(uMode==5){   /* đá tảng: cùng vật liệu đá của địa hình, thêm rêu ở mặt hướng lên */
    float n1=tnz(wp*0.5), n2=tnz(wp*1.3+11.3), n3=vnoise(wp*3.2+5.0); base=rockCol(wp,n2,n3)*(0.9+0.2*n1);
    float moss=smoothstep(0.62,0.88,Ng.y+(n1-0.5)*0.5)*0.85; base=mix(base,vec3(0.055,0.11,0.03)*(0.7+0.6*n3),moss); trough=mix(0.8,0.95,moss);
    float fd=1.0-smoothstep(25.0,80.0,vz); if(fd>0.0){ float e=0.04, h0=tnz(wp*2.2), hx=tnz((wp+vec3(e,0.0,0.0))*2.2), hz=tnz((wp+vec3(0.0,0.0,e))*2.2); vec3 g=vec3(hx-h0,0.0,hz-h0)/e; g-=N*dot(g,N); N=normalize(N-g*0.30*fd); } }
  if(uMode==2){ float sh=clamp(uv.x,0.0,1.0); base*=mix(0.30,1.0,sh*sh*(3.0-2.0*sh)); cutm=1.0; }   /* lá: tối ở gốc / phía trong tán, sáng ở ngọn / ngoài tán */
  float nv=max(dot(N,V),1e-3);
  float rough=trough>=0.0?trough:clamp(1.0-uSpec*0.9,0.06,1.0);
  if(uHasTex==0&&uMode==0){ rough=clamp(rough*(0.88+0.24*vnoise(wp*5.0+vec3(3.1))),0.06,1.0); base*=0.94+0.12*vnoise(wp*11.0); }
  if(uPlane==1 && ((int(floor(wp.x))+int(floor(wp.z)))&1)!=0) base*=0.78;
  vec3 F0=uSpecOn==1?mix(vec3(0.04),base,uMetal):vec3(0.0); float a=max(rough*rough,0.02); vec3 dBase=base*(1.0-uMetal);
  vec3 Li=uSunC*uInten*cloudSh(wp); float nl=max(dot(N,uLd),0.0), ngl=max(dot(Ng,uLd),0.0);
  vec2 aoc=vec2(1.0); if(uAOon==1) aoc=texelFetch(uAO,ivec2(gl_FragCoord.xy),0).rg;
  float shd=1.0; if(nl>0.0||cutm>0.5) shd=shadowPCSS(wp,ngl)*aoc.g;
  vec3 Fv=fres(F0,nv); vec3 col=vec3(0.0);
  if(nl>0.0&&uInten>0.0){ col+=dBase*(vec3(1.0)-Fv)*nl*Li*shd; if(uSpecOn==1) col+=specBRDF(N,V,uLd,F0,a)*(nl*PI)*Li*shd; }
  if(cutm>0.5){ float tr=max(dot(-N,uLd),0.0); col+=dBase*Li*tr*0.65*mix(shd,1.0,0.5); }
  vec3 irr=max(shEval(N),vec3(0.0))*uAmb*0.75*uEnvK;
  vec3 aoCol=mix(vec3(aoc.r),vec3(1.0),0.5*base);
  vec3 Fr=F0+(max(vec3(1.0-rough),F0)-F0)*pow(1.0-nv,5.0);
  col+=dBase*(vec3(1.0)-Fr)*irr*aoCol;
  col+=dBase*uSunC*uInten*0.10*clamp(0.5-0.5*N.y,0.0,1.0)*max(uLd.y,0.0)*vec3(0.95,0.85,0.70)*aoCol;   /* ánh nắng nảy lên từ mặt đất vào phía bóng của vật */
  if(uSpecOn==1){ vec3 R=reflect(-V,N); R=normalize(mix(R,N,rough*rough));
    vec3 e=textureLod(uEnv,envuv(R),rough*5.5).rgb*uAmb*0.75*uEnvK; float so=pow(clamp(aoc.r,0.0,1.0),0.5+rough);
    col+=e*Fr*so*clamp(1.0+2.0*dot(R,Ng),0.0,1.0); }
  for(int q=0;q<uNPL;q++){ vec3 L=uPLp[q].xyz-wp; float dd=length(L); if(dd>=uPLp[q].w||dd<1e-5) continue; float at=1.0-dd/uPLp[q].w; at*=at*uPLc[q].w; L/=dd;
    float nd=dot(N,L); if(nd<=0.0) continue; if(q<uNPS) at*=pointShadow(q,wp,nd); vec3 Lc=uPLc[q].rgb*at;
    col+=dBase*(vec3(1.0)-Fv)*nd*Lc; if(uSpecOn==1) col+=specBRDF(N,V,L,F0,a)*(nd*PI)*Lc*0.6; }
  col+=base*uEmit*1.5;
  if(uFog==1) col=fogMix(col,wp,vz,uSunC,uInten,uFogC,uFogS,uFogW);
  col=clamp(col,vec3(0.0),vec3(24.0)); float m=max(col.r,max(col.g,col.b));
  oC=vec4(col/(1.0+m),1.0); oId=uId;
});

/* lượt nước (sau khi đã có ảnh HDR của phần đặc): khúc xạ nhìn xuyên đáy, hấp thụ theo độ sâu (Beer-Lambert), caustics, phản chiếu trời + SSR, Fresnel, chói mặt trời, bọt ven bờ */
static const char *FS_WATER = GLSL_HEAD FXC_COMMON "const float GSMS=" SMS_F ";\n" FXC_LIGHT GLSL(
in vec3 wp; in vec3 wn; in vec2 uv; in float vz;
out vec4 o;
uniform vec3 uCol,uSunC,uFogC;
uniform float uInten,uAmb,uFogS,uFogW,uEnvK;
uniform int uFog,uSpecOn;
uniform sampler2D uCur,uDep,uEnv;
float caus(vec2 p,float t){ vec2 q=p*0.9; float v=0.0; float a=1.0; for(int i=0;i<3;i++){ q=q.yx*1.37+vec2(sin(q.y*1.7+t*0.8),cos(q.x*1.3-t*0.6))*0.9; v+=a*abs(sin(q.x*2.1)*sin(q.y*2.1)); a*=0.5; } return pow(clamp(1.0-v*0.8,0.0,1.0),4.0); }
void main(){
  ivec2 ip=ivec2(gl_FragCoord.xy); float d0=texelFetch(uDep,ip,0).r; float zo=d0>=1.0?1e6:zlin(d0);
  if(zo<vz*0.998-0.01) discard;
  vec3 V=normalize(uEye-wp); float fpx=uProj.x*uSz.x*0.5; float fp=vz/fpx; float lv; vec3 N=waterN(wp,uTime,fp,lv); if(dot(N,V)<0.0) N=-N;
  float nv=max(dot(N,V),1e-3); float rough=clamp(sqrt(0.0025+lv),0.05,0.6);
  vec2 ndc=gl_FragCoord.xy/uSz*2.0-1.0; vec3 rayv=vec3((ndc.x-uProj.z)/uProj.x,-(ndc.y-uProj.w)/uProj.y,1.0);
  vec3 Nv=w2v(N); float th0=max(zo-vz,0.0);
  vec2 off=vec2(Nv.x,-Nv.y)*min(th0,2.0)*0.30*fpx/max(vz,0.1);
  vec2 fcR=clamp(gl_FragCoord.xy+off,vec2(1.0),uSz-1.0); float dR=texelFetch(uDep,ivec2(fcR),0).r; float zR=dR>=1.0?1e6:zlin(dR);
  if(zR<vz){ fcR=gl_FragCoord.xy; dR=d0; zR=zo; }
  vec4 bs=texelFetch(uCur,ivec2(fcR),0); float thR=max(zR-vz,0.0); float path=thR*length(rayv); if(zR>=1e5) path=60.0;
  vec3 skyIrr=max(shEval(vec3(0.0,1.0,0.0)),vec3(0.0))*uAmb*0.75*uEnvK; float csh=cloudSh(wp); float sunUp=max(uLd.y,0.0)*csh;
  vec3 bottom=bs.a>0.5?bs.rgb/bs.a:uCol*skyIrr*3.0;
  if(zR<1e5&&bs.a>0.5){ vec3 Pb=uEye+v2w(vpos(fcR,dR)); float cs=caus(Pb.xz,uTime); bottom*=1.0+cs*1.7*exp(-thR*0.30)*sunUp; }
  vec3 T=exp(-path*vec3(0.32,0.055,0.03));
  vec3 scat=uCol*(skyIrr+uSunC*uInten*0.35*sunUp)*2.6;
  vec3 body=bottom*T+scat*(vec3(1.0)-T);
  vec3 R=reflect(-V,N); if(R.y<0.0) R=normalize(vec3(R.x,-R.y*0.5,R.z));
  vec3 sky=textureLod(uEnv,envuv(R),rough*5.5).rgb*uAmb*0.75*uEnvK; vec3 refl=sky;
  vec3 Pv=rayv*vz; vec3 Rv=w2v(R);
  if(Rv.z>0.02){
    float stp=0.05+0.012*Pv.z; float t=stp*ign(gl_FragCoord.xy), tp=0.0; bool hit=false;
    for(int i=0;i<40;i++){ tp=t; t+=stp; stp*=1.12; vec3 Q=Pv+Rv*t; if(Q.z<0.1) break; vec2 fc=pj(Q); if(fc.x<0.0||fc.y<0.0||fc.x>=uSz.x||fc.y>=uSz.y) break;
      float ds=texelFetch(uDep,ivec2(fc),0).r; if(ds>=1.0) continue; float dz=Q.z-zlin(ds); if(dz>0.0&&dz<stp*2.0+0.12){ hit=true; break; } }
    if(hit){ float lo=tp, hi=t; for(int k=0;k<6;k++){ float mid=0.5*(lo+hi); vec3 Qm=Pv+Rv*mid; vec2 fm=clamp(pj(Qm),vec2(0.0),uSz-1.0); if(Qm.z>zlin(texelFetch(uDep,ivec2(fm),0).r)) hi=mid; else lo=mid; }
      vec2 fh=clamp(pj(Pv+Rv*hi),vec2(0.0),uSz-1.0); vec4 hs=texelFetch(uCur,ivec2(fh),0);
      if(hs.a>0.6){ vec2 e=min(fh/uSz,1.0-fh/uSz); float conf=smoothstep(0.0,0.1,min(e.x,e.y))*smoothstep(0.02,0.25,Rv.z); refl=mix(sky,hs.rgb/hs.a,conf); } }
  }
  float F=0.02+0.98*pow(1.0-nv,5.0);
  float shd=shadowPCSS(wp,max(uLd.y,0.05)); vec3 spec=vec3(0.0);
  if(uSpecOn==1&&uLd.y>0.0){ float a=sqrt(max(rough*rough,0.03)*max(rough*rough,0.03)+lv); spec=specBRDF(N,V,uLd,vec3(0.02),a)*(max(dot(N,uLd),0.0)*PI)*uSunC*uInten*shd*csh; }
  vec3 col=body*(1.0-F)+refl*F+spec;
  float fm=1.0-smoothstep(0.0,0.20,th0); float fn=vnoise(vec3(wp.xz*2.3,uTime*0.4))*0.6+vnoise(vec3(wp.xz*8.0,uTime*0.7))*0.4;
  float foam=smoothstep(0.46,0.72,fn+fm*0.8)*fm*(1.0-smoothstep(40.0,120.0,vz));
  col=mix(col,vec3(0.9,0.93,0.95)*(skyIrr*1.4+uSunC*uInten*0.7*sunUp*shd),foam*0.7);
  if(uFog==1) col=fogMix(col,wp,vz,uSunC,uInten,uFogC,uFogS,uFogW);
  o=vec4(max(col,vec3(0.0)),1.0);
});

/* phản chiếu trong màn hình (SSR): đi tia trong không gian nhìn, tinh chỉnh nhị phân; phần bầu trời đã có trong IBL nên chỉ cộng phần chênh */
static const char *FS_SSR = GLSL_HEAD FXC_COMMON GLSL(
out vec4 o; uniform sampler2D uHdr,uDep,uNrm,uEnv; uniform int uOn; uniform float uAmb,uEnvK;
void main(){
  ivec2 ip=ivec2(gl_FragCoord.xy); vec4 s=texelFetch(uHdr,ip,0); vec3 col=dec(s); float cov=s.a;
  if(uOn==1&&cov>0.6){
    float d=texelFetch(uDep,ip,0).r; vec4 nr=texelFetch(uNrm,ip,0); float rough=nr.b/max(nr.a,1e-3);
    if(d<1.0&&rough<0.5){
      vec3 N=octd((nr.rg/max(nr.a,1e-3))*2.0-1.0); vec3 P=vpos(gl_FragCoord.xy,d); vec3 Vd=normalize(P); vec3 Rv=reflect(Vd,N);
      float nv=clamp(dot(N,-Vd),0.0,1.0);
      vec3 Nw=v2w(N), Rw=v2w(Rv);
      if(Rv.z>0.02&&!(Nw.y>0.5&&Rw.y<0.02)){
        float stp=0.05+0.012*P.z; float t=stp*ign(gl_FragCoord.xy), tp=0.0; bool hit=false;
        for(int i=0;i<40;i++){
          tp=t; t+=stp; stp*=1.12; vec3 Q=P+Rv*t; if(Q.z<0.1) break;
          vec2 fc=pj(Q); if(fc.x<0.0||fc.y<0.0||fc.x>=uSz.x||fc.y>=uSz.y) break;
          float ds=texelFetch(uDep,ivec2(fc),0).r; if(ds>=1.0) continue;
          float dz=Q.z-zlin(ds); if(dz>0.0&&dz<stp*2.0+0.12){ hit=true; break; }
        }
        if(hit){
          float lo=tp, hi=t;
          for(int k=0;k<6;k++){ float mid=0.5*(lo+hi); vec3 Qm=P+Rv*mid; vec2 fm=clamp(pj(Qm),vec2(0.0),uSz-1.0); if(Qm.z>zlin(texelFetch(uDep,ivec2(fm),0).r)) hi=mid; else lo=mid; }
          vec3 Qh=P+Rv*hi; vec2 fh=clamp(pj(Qh),vec2(0.0),uSz-1.0); vec4 hs=texelFetch(uHdr,ivec2(fh),0);
          if(hs.a>0.6){
            vec3 rc=dec(hs)/hs.a; vec2 e=min(fh/uSz,1.0-fh/uSz);
            float fade=smoothstep(0.0,0.1,min(e.x,e.y))*(1.0-smoothstep(0.25,0.5,rough))*smoothstep(0.02,0.25,Rv.z);
            vec3 sky=textureLod(uEnv,envuv(v2w(Rv)),rough*5.5).rgb*uAmb*0.75*uEnvK;
            vec3 Fr=vec3(0.04)+(max(vec3(1.0-rough),vec3(0.04))-vec3(0.04))*pow(1.0-nv,5.0);
            col+=cov*fade*Fr*(rc-sky);
          }
        }
      }
    }
  }
  o=vec4(max(col,vec3(0.0)),cov);
});


/* xoá phông (DoF): thu gom theo vòng xoắn, bán kính mờ lấy theo độ sâu; mẫu ở gần hơn tâm dùng bán kính của chính nó nên không tràn màu nền sang vật nét phía trước */
static const char *FS_DOF = GLSL_HEAD FXC_COMMON GLSL(
out vec4 o; uniform sampler2D uCur,uDep; uniform float uFocus,uA,uFrame;
float cap(){ return clamp(14.0*uSz.y/540.0,8.0,24.0); }
float coc(float d){ if(d>=1.0) return 0.0; float z=zlin(d); return min(uA*abs(1.0/uFocus-1.0/z)*uProj.x*0.5*uSz.x,cap()); }
void main(){
  ivec2 ip=ivec2(gl_FragCoord.xy); vec4 c0=texelFetch(uCur,ip,0); float d0=texelFetch(uDep,ip,0).r; float cc=coc(d0); float zc=d0>=1.0?1e9:zlin(d0);
  float foc=cc; vec4 acc=c0; float ws=1.0; float rot=ign(gl_FragCoord.xy+uFrame*7.0)*6.2831853;
  for(int i=0;i<24;i++){
    float r=sqrt((float(i)+0.5)/24.0)*cap(); float t=float(i)*2.39996323+rot; vec2 fc=gl_FragCoord.xy+r*vec2(cos(t),sin(t));
    if(fc.x<0.0||fc.y<0.0||fc.x>=uSz.x||fc.y>=uSz.y) continue;
    float ds=texelFetch(uDep,ivec2(fc),0).r; float cs=coc(ds); float zs=ds>=1.0?1e9:zlin(ds);
    float reach=zs<zc-0.05*zc?cs:max(cc,0.0)*(zs>zc+0.05*zc?1.0:max(cs,cc)/max(cc,1e-3));
    if(zs<zc-0.05*zc) reach=cs; else reach=cc;
    if(reach>=r){ acc+=texelFetch(uCur,ivec2(fc),0); ws+=1.0; }
  }
  o=acc/ws; });

static const char *FS_ACC = GLSL_HEAD GLSL(
out vec4 o; uniform sampler2D uCur,uHist; uniform float uW;
void main(){ ivec2 p=ivec2(gl_FragCoord.xy); vec4 c=max(texelFetch(uCur,p,0),vec4(0.0)); if(uW>=1.0){ o=c; return; } o=mix(texelFetch(uHist,p,0),c,uW); });

static const char *FS_BD = GLSL_HEAD GLSL(
out vec4 o; uniform sampler2D uIn; uniform vec2 uTexel,uInv; uniform int uFirst;
vec3 T(vec2 uv,float x,float y){ vec3 c=min(texture(uIn,uv+vec2(x,y)*uTexel).rgb,vec3(32.0)); if(uFirst==1){ float l=dot(c,vec3(0.2126,0.7152,0.0722)); c*=0.12+smoothstep(0.7,3.0,l); } return c; }
void main(){ vec2 uv=gl_FragCoord.xy*uInv;
  vec3 A=T(uv,-2.0,-2.0),B=T(uv,0.0,-2.0),C=T(uv,2.0,-2.0),D=T(uv,-1.0,-1.0),E=T(uv,1.0,-1.0),F=T(uv,-2.0,0.0),G=T(uv,0.0,0.0),H=T(uv,2.0,0.0),I=T(uv,-1.0,1.0),J=T(uv,1.0,1.0),K=T(uv,-2.0,2.0),L=T(uv,0.0,2.0),M=T(uv,2.0,2.0);
  o=vec4((D+E+I+J)*0.125+(A+B+F+G)*0.03125+(B+C+G+H)*0.03125+(F+G+K+L)*0.03125+(G+H+L+M)*0.03125,1.0); });

static const char *FS_BU = GLSL_HEAD GLSL(
out vec4 o; uniform sampler2D uIn; uniform vec2 uTexel,uInv; uniform float uW;
void main(){ vec2 uv=gl_FragCoord.xy*uInv; vec3 s=vec3(0.0);
  s+=texture(uIn,uv+vec2(-1.0,-1.0)*uTexel).rgb; s+=texture(uIn,uv+vec2(0.0,-1.0)*uTexel).rgb*2.0; s+=texture(uIn,uv+vec2(1.0,-1.0)*uTexel).rgb;
  s+=texture(uIn,uv+vec2(-1.0,0.0)*uTexel).rgb*2.0; s+=texture(uIn,uv).rgb*4.0; s+=texture(uIn,uv+vec2(1.0,0.0)*uTexel).rgb*2.0;
  s+=texture(uIn,uv+vec2(-1.0,1.0)*uTexel).rgb; s+=texture(uIn,uv+vec2(0.0,1.0)*uTexel).rgb*2.0; s+=texture(uIn,uv+vec2(1.0,1.0)*uTexel).rgb;
  o=vec4(s*(uW/16.0),0.0); });

/* phơi sáng tự động trên GPU (không đọc ngược về CPU): lấy độ sáng trung bình của phần có hình từ mip nhỏ nhất rồi làm mượt theo thời gian */
static const char *FS_EXP = GLSL_HEAD GLSL(
out vec4 o; uniform sampler2D uAcc,uPrev; uniform float uDt,uAuto; uniform int uInit;
void main(){ vec4 m=textureLod(uAcc,vec2(0.5),30.0); float a=max(m.a,0.02); vec3 c=m.rgb/a; float L=dot(c,vec3(0.2126,0.7152,0.0722));
  float target=uAuto>0.5?clamp(pow(0.34/max(L,1e-3),0.55),0.75,1.3):1.0; float prev=texelFetch(uPrev,ivec2(0),0).r;
  float e=uInit==1?target:mix(prev,target,1.0-exp(-uDt*2.5)); o=vec4(e,L,a,1.0); });

/* ghép cuối: bloom + tia sáng mặt trời + phơi sáng + ACES + màu (look) + sRGB + dither; xuất màu nhân sẵn alpha như đường cũ */
static const char *FS_COMP = GLSL_HEAD GLSL(
out vec4 o; uniform sampler2D uAcc,uBloom,uExp; uniform vec2 uSz,uSun; uniform float uBloomK,uEV,uShaft,uCon,uSat,uFlare; uniform vec3 uST,uHT,uSunC;
float ign(vec2 p){ return fract(52.9829189*fract(dot(p,vec2(0.06711056,0.00583715)))); }
vec3 aces(vec3 x){ return clamp((x*(2.51*x+0.03))/(x*(2.43*x+0.59)+0.14),0.0,1.0); }
vec3 oetf(vec3 c){ c=clamp(c,0.0,1.0); return mix(c*12.92,1.055*pow(c,vec3(1.0/2.4))-0.055,step(0.0031308,c)); }
vec3 look(vec3 c){ float l=dot(c,vec3(0.2126,0.7152,0.0722)); c=mix(vec3(l),c,uSat); c=mix(c*uST,c*uHT,smoothstep(0.15,0.75,l)); c=clamp(c,0.0,1.0); vec3 g=oetf(c); g=clamp((g-0.5)*uCon+0.5,0.0,1.0); return g; }
void main(){
  ivec2 ip=ivec2(gl_FragCoord.xy); vec4 s=texelFetch(uAcc,ip,0); float a=clamp(s.a,0.0,1.0); vec3 hdr=a>0.0?s.rgb/a:vec3(0.0);
  float ex=texelFetch(uExp,ivec2(0),0).r*exp2(uEV)*0.6; vec2 uv=gl_FragCoord.xy/uSz;
  vec3 E=texture(uBloom,uv).rgb*uBloomK;
  if(uShaft>0.0){ vec2 sd=uSun-uv; vec2 st=sd/24.0; vec2 p=uv+st*ign(gl_FragCoord.xy); float acc=0.0, ws=0.0, dc=1.0;
    for(int i=0;i<24;i++){ p+=st; if(p.x<0.0||p.y<0.0||p.x>1.0||p.y>1.0){ dc*=0.9; continue; } float aa=texelFetch(uAcc,ivec2(p*uSz),0).a; acc+=(1.0-aa)*dc; ws+=dc; dc*=0.94; }
    float dist=length(sd*vec2(uSz.x/uSz.y,1.0)); E+=uSunC*(acc/max(ws,1e-3))*uShaft/(1.0+dist*dist*5.0); }
  if(uFlare>0.0){   /* chói nắng ống kính: quầng + 6 tia + vài bóng ma dọc đường qua tâm ảnh; mờ đi khi mặt trời bị vật che */
    float asp=uSz.x/uSz.y; vec2 d=(uv-uSun)*vec2(asp,1.0); float r=length(d); float vis=0.0;
    for(int i=0;i<5;i++){ vec2 oo=vec2(cos(float(i)*1.2566),sin(float(i)*1.2566))*0.012; vis+=1.0-texelFetch(uAcc,ivec2(clamp((uSun+oo)*uSz,vec2(0.0),uSz-1.0)),0).a; } vis/=5.0;
    float glare=exp(-r*12.0)*0.8+exp(-r*3.2)*0.10; float ang=atan(d.y,d.x); float star=pow(abs(cos(ang*3.0+0.3)),30.0)*exp(-r*5.0)*0.35;
    vec3 gh=vec3(0.0); vec2 ax=vec2(0.5)-uSun;
    for(int i=0;i<4;i++){ vec2 gp=uSun+ax*(0.45*float(i+1)); float gr=length((uv-gp)*vec2(asp,1.0)); float rad=0.035+0.02*float(i); float ring=smoothstep(rad,rad*0.7,gr)*0.35+exp(-pow((gr-rad)/(rad*0.25),2.0))*0.25;
      vec3 tint=vec3(0.9+0.1*sin(float(i)*2.0),0.8+0.2*cos(float(i)*1.3),1.0-0.15*float(i)); gh+=tint*ring*0.25/(1.0+float(i)); }
    E+=uSunC*(glare+star+gh)*vis*uFlare; }
  E*=ex;
  vec3 scene=look(aces(hdr*ex+E)); vec3 bg=look(aces(E));
  vec3 rgb=a*scene+(1.0-a)*bg;
  float dn=(ign(gl_FragCoord.xy)-0.5)/255.0; rgb=max(rgb+dn*step(1e-5,rgb),vec3(0.0));
  o=vec4(rgb,a); });
/* ---------------- C: khởi tạo, cấp phát, chạy chuỗi FX ---------------- */
static const float LOOKP[4][8] = {   /* tương phản, bão hoà, màu bóng tối (rgb), màu vùng sáng (rgb) */
    {1.10f, 1.18f, .94f, 1.00f, 1.07f, 1.06f, 1.00f, .93f}, {1.04f, 1.10f, 1, 1, 1, 1, 1, 1},
    {1.12f, 1.28f, .97f, 1.00f, 1.03f, 1.03f, 1.00f, .97f}, {1.00f, 1.00f, 1, 1, 1, 1, 1, 1}};
#define FX_ACC_MAX 24      /* số khung gom mẫu tối đa khi đứng yên (siêu lấy mẫu theo thời gian) */
#define FX_NB 5            /* số mức bloom */
static struct {
    int state, w, h; GLu idrb;
    GLu pre, pbr, ao, aob, ssr, acc, bd, bu, ex, comp, dof, doffbo, t_dof, water, watfbo, t_wat;
    GLu mfbo, rb_hdr, rb_nrm, rb_dep, rsfbo, t_hdr, t_nrm, t_dep;
    GLu aofbo[2], t_ao[2], curfbo, t_cur, accfbo[2], t_acc[2], bfbo[FX_NB], t_b[FX_NB], exfbo[2], t_ex[2], foutfbo, t_fout;
    int bw[FX_NB], bh[FX_NB], hist, ex_cur, ex_init, n; unsigned long long sig; double t_last; int dbg;
} FX;
static int fx_used;   /* khung vừa vẽ đi qua đường FX (gpu_render đọc từ foutfbo) */

static void fx_chk(const char *what) { if (!FX.dbg) return; GLe e = glGetError(); if (e) fprintf(stderr, "FX: loi GL 0x%x sau %s\n", e, what); }
static void fx_tex(GLu *t, GLe ifmt, GLe type, int w, int h, GLi minf) {
    if (!*t) glGenTextures(1, t);
    glBindTexture(0x0DE1, *t); glTexImage2D(0x0DE1, 0, ifmt, w, h, 0, ifmt == 0x8CAC ? 0x1902 : 0x1908, type, NULL);
    glTexParameteri(0x0DE1, 0x2801, minf); glTexParameteri(0x0DE1, 0x2800, minf == 0x2600 ? 0x2600 : 0x2601);
    glTexParameteri(0x0DE1, 0x2802, 0x812F); glTexParameteri(0x0DE1, 0x2803, 0x812F);
}
static int fx_fbo_tex(GLu *f, GLu t) {
    if (!*f) glGenFramebuffers(1, f);
    glBindFramebuffer(0x8D40, *f); glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, t, 0);
    return glCheckFramebufferStatus(0x8D40) == 0x8CD5;
}
static int fx_init(void) {
    if (FX.state) return FX.state > 0;
    FX.state = -1; FX.dbg = getenv("GK_FXDEBUG") != NULL;
    { const char *e = getenv("GK_FX"); if (e && atoi(e) == 0) return 0; }
    if (!gpu_init() || !ctx_current()) return 0;
    FX.pre = prog_build(VS_SCENE, FS_PRE); FX.pbr = prog_build(VS_SCENE, FS_PBR);
    FX.ao = prog_build(VS_FULL, FS_AO); FX.aob = prog_build(VS_FULL, FS_AOB); FX.ssr = prog_build(VS_FULL, FS_SSR); FX.acc = prog_build(VS_FULL, FS_ACC);
    FX.bd = prog_build(VS_FULL, FS_BD); FX.bu = prog_build(VS_FULL, FS_BU); FX.ex = prog_build(VS_FULL, FS_EXP); FX.comp = prog_build(VS_FULL, FS_COMP); FX.dof = prog_build(VS_FULL, FS_DOF); FX.water = prog_build(VS_SCENE, FS_WATER);
    if (!FX.pre || !FX.pbr || !FX.ao || !FX.aob || !FX.ssr || !FX.acc || !FX.bd || !FX.bu || !FX.ex || !FX.comp || !FX.dof || !FX.water) { fprintf(stderr, "FX: khong bien dich duoc shader -> dung GPU thuong\n"); return 0; }
    FX.state = 1; return 1;
}
static int fx_alloc(int w, int h) {
    if (FX.mfbo && FX.w == w && FX.h == h && FX.idrb == G.rb_id) return 1;
    if (FX.mfbo) { glDeleteFramebuffers(1, &FX.mfbo); GLu r[3] = {FX.rb_hdr, FX.rb_nrm, FX.rb_dep}; glDeleteRenderbuffers(3, r); FX.mfbo = 0; }
    FX.rb_hdr = rb_make(0x881A, G.samples, w, h); FX.rb_nrm = rb_make(0x881A, G.samples, w, h); FX.rb_dep = rb_make(0x8CAC, G.samples, w, h);
    glGenFramebuffers(1, &FX.mfbo); glBindFramebuffer(0x8D40, FX.mfbo);
    glFramebufferRenderbuffer(0x8D40, 0x8CE0, 0x8D41, FX.rb_hdr); glFramebufferRenderbuffer(0x8D40, 0x8CE1, 0x8D41, G.rb_id);
    glFramebufferRenderbuffer(0x8D40, 0x8CE2, 0x8D41, FX.rb_nrm); glFramebufferRenderbuffer(0x8D40, 0x8D00, 0x8D41, FX.rb_dep);
    { static const GLe b[3] = {0x8CE0, 0x8CE1, 0x8CE2}; glDrawBuffers(3, b); }
    if (glCheckFramebufferStatus(0x8D40) != 0x8CD5) { FX.mfbo = 0; return 0; }
    glActiveTexture(0x84C0);
    fx_tex(&FX.t_hdr, 0x881A, 0x1406, w, h, 0x2600); fx_tex(&FX.t_nrm, 0x881A, 0x1406, w, h, 0x2600); fx_tex(&FX.t_dep, 0x8CAC, 0x1406, w, h, 0x2600);
    if (!FX.rsfbo) glGenFramebuffers(1, &FX.rsfbo);
    glBindFramebuffer(0x8D40, FX.rsfbo); glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, FX.t_hdr, 0); glFramebufferTexture2D(0x8D40, 0x8CE1, 0x0DE1, FX.t_nrm, 0);
    glFramebufferTexture2D(0x8D40, 0x8D00, 0x0DE1, FX.t_dep, 0);
    { static const GLe b[2] = {0x8CE0, 0x8CE1}; glDrawBuffers(2, b); }
    if (glCheckFramebufferStatus(0x8D40) != 0x8CD5) { FX.mfbo = 0; return 0; }
    int ok = 1;
    for (int i = 0; i < 2; i++) {
        fx_tex(&FX.t_ao[i], 0x8058, 0x1401, w, h, 0x2601); ok &= fx_fbo_tex(&FX.aofbo[i], FX.t_ao[i]);
        fx_tex(&FX.t_acc[i], 0x881A, 0x1406, w, h, 0x2703); ok &= fx_fbo_tex(&FX.accfbo[i], FX.t_acc[i]);
        fx_tex(&FX.t_ex[i], 0x881A, 0x1406, 1, 1, 0x2600); ok &= fx_fbo_tex(&FX.exfbo[i], FX.t_ex[i]);
    }
    fx_tex(&FX.t_dof, 0x881A, 0x1406, w, h, 0x2601); ok &= fx_fbo_tex(&FX.doffbo, FX.t_dof);
    fx_tex(&FX.t_wat, 0x881A, 0x1406, w, h, 0x2601); ok &= fx_fbo_tex(&FX.watfbo, FX.t_wat);
    fx_tex(&FX.t_cur, 0x881A, 0x1406, w, h, 0x2601); ok &= fx_fbo_tex(&FX.curfbo, FX.t_cur);
    fx_tex(&FX.t_fout, 0x8058, 0x1401, w, h, 0x2601); ok &= fx_fbo_tex(&FX.foutfbo, FX.t_fout);
    for (int i = 0; i < FX_NB; i++) {
        FX.bw[i] = (i ? FX.bw[i - 1] : w) / 2; FX.bh[i] = (i ? FX.bh[i - 1] : h) / 2; if (FX.bw[i] < 1) FX.bw[i] = 1; if (FX.bh[i] < 1) FX.bh[i] = 1;
        fx_tex(&FX.t_b[i], 0x881A, 0x1406, FX.bw[i], FX.bh[i], 0x2601); ok &= fx_fbo_tex(&FX.bfbo[i], FX.t_b[i]);
    }
    if (!ok) { FX.mfbo = 0; return 0; }
    FX.w = w; FX.h = h; FX.idrb = G.rb_id; FX.n = 0; FX.sig = 0; FX.hist = 0; FX.ex_init = 0; return 1;
}
static void fx_cam(GLu p, int x0, int y0, int w, int h) { set_cam(p, x0, y0, w, h); glUniform2f(UL(p, "uSz"), (float)w, (float)h); }
static void fx_unit(int u, GLu t) { glActiveTexture(0x84C0 + u); glBindTexture(0x0DE1, t); }
static void fx_fs(void) { glBindVertexArray(G.vao0); glDrawArrays(4, 0, 3); }
static void fx_target(GLu f, int w, int h) { glBindFramebuffer(0x8D40, f); glViewport(0, 0, w, h); }
static float fx_scene_radius(void) {   /* bán kính bao toàn cảnh (bỏ mặt phẳng) để chọn bán kính AO theo cỡ cảnh */
    float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f}; int any = 0;
    for (int i = 0; i < sc.n; i++) { Obj *o = &sc.o[i]; if (!vis[i] || o->shape == SH_EMPTY || o->shape == SH_PLANE) continue; int mh = mesh_of(o); if (!MNT[mh]) continue;
        const float *b = mesh_bb(mh); for (int q = 0; q < 8; q++) { float p[3] = {q & 1 ? b[3] : b[0], q & 2 ? b[4] : b[1], q & 4 ? b[5] : b[2]}, v[3]; m4_pt(&wm[i], p, v); box_add(mn, mx, v, v); any = 1; } }
    if (!any) return 4.f; float ex = mx[0] - mn[0], ey = mx[1] - mn[1], ez = mx[2] - mn[2]; return sqrtf(ex * ex + ey * ey + ez * ez) * .5f;
}
static unsigned long long fx_sig(int w, int h, int q) {
    unsigned long long s = pt_view_sig(pt_geo_sig(), w, h); s = fnv_mix(s, &fxc, sizeof fxc); s = fnv_mix(s, &q, sizeof q); s = fnv_mix(s, &fx_time, sizeof fx_time); return s;
}

/* Một khung hình đầy đủ. n = chỉ số khung gom mẫu (0 = không lệch). q: 1 = đủ chất lượng (đứng yên / xuất ảnh), 0 = đang thao tác (nhẹ). */
static void fx_frame(int x0, int y0, int w, int h, int n, int q, const SMap *sm, int nps) {
    { const float a = .7548776662f, b = .5698402910f; fx_jx = (fmodf(.5f + n * a, 1.f) - .5f) * 2.f / w; fx_jy = (fmodf(.5f + n * b, 1.f) - .5f) * 2.f / h; }
    if (n == 0) fx_jx = fx_jy = 0;
    pt_env_update();   /* bản đồ môi trường + SH9 + màu nắng từ bầu trời đang hiển thị */
    glDisable(0x0BE2);
    /* 1) lượt vẽ trước: độ sâu + pháp tuyến/độ nhám (MSAA) */
    glBindFramebuffer(0x8D40, FX.mfbo); glViewport(0, 0, w, h); glEnable(0x0B71); glDepthFunc(0x0201); glDepthMask(1);
    { static const GLe all[3] = {0x8CE0, 0x8CE1, 0x8CE2}; glDrawBuffers(3, all); float z[4] = {0}, one = 1; GLi no = -1;
      glClearBufferfv(0x1800, 0, z); glClearBufferiv(0x1800, 1, &no); glClearBufferfv(0x1800, 2, z); glClearBufferfv(0x1801, 0, &one); }
    { static const GLe b[3] = {0, 0, 0x8CE2}; glDrawBuffers(3, b); }
    GLu p = FX.pre; glUseProgram(p); fx_cam(p, x0, y0, w, h); glUniform1i(UL(p, "uTex"), 0); glUniform1f(UL(p, "uTime"), fx_time); dro_filter = 1; draw_objs(p, 1); fx_chk("prepass");
    /* 2) giải MSAA độ sâu + pháp tuyến */
    glBindFramebuffer(0x8CA8, FX.mfbo); glBindFramebuffer(0x8CA9, FX.rsfbo);
    { static const GLe b[2] = {0, 0x8CE1}; glReadBuffer(0x8CE2); glDrawBuffers(2, b); glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, 0x4000, 0x2600); }
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, 0x100, 0x2600); fx_chk("resolve depth");
    /* 3) AO + bóng tiếp xúc (nửa độ phân giải không cần: chạy đủ độ phân giải, lọc hai chiều theo độ sâu) */
    int hasw = 0; float fogh = 0; for (int i = 0; i < sc.n; i++) if (sc.o[i].water == 1 && vis[i] && sc.o[i].active && sc.o[i].shape != SH_EMPTY) { if (!hasw) fogh = wm[i].m[7]; hasw = 1; }   /* fogh: mực nước = đáy lớp sương thung lũng */
    int aoOn = fxc.ao; float R = fx_scene_radius(), rad = R * .09f; if (rad < .18f) rad = .18f; if (rad > 2.2f) rad = 2.2f;
    if (aoOn) {
        p = FX.ao; fx_target(FX.aofbo[0], w, h); glUseProgram(p); fx_cam(p, x0, y0, w, h);
        fx_unit(0, FX.t_dep); fx_unit(1, FX.t_nrm); glUniform1i(UL(p, "uDep"), 0); glUniform1i(UL(p, "uNrm"), 1);
        glUniform3f(UL(p, "uLd"), Ld[0], Ld[1], Ld[2]); glUniform1f(UL(p, "uRad"), rad); glUniform1f(UL(p, "uFrame"), (float)n);
        glUniform1i(UL(p, "uDirs"), q ? 6 : 3); glUniform1i(UL(p, "uSteps"), q ? 7 : 4); glUniform1i(UL(p, "uCS"), q && lt.shadows && Ld[1] > .02f);
        fx_fs();
        p = FX.aob; glUseProgram(p); glUniform2f(UL(p, "uSz"), (float)w, (float)h); glUniform1i(UL(p, "uIn"), 0); glUniform1i(UL(p, "uDep"), 1); fx_unit(1, FX.t_dep);
        fx_target(FX.aofbo[1], w, h); fx_unit(0, FX.t_ao[0]); glUniform2f(UL(p, "uDir"), 1.f, 0.f); fx_fs();
        fx_target(FX.aofbo[0], w, h); fx_unit(0, FX.t_ao[1]); glUniform2f(UL(p, "uDir"), 0.f, 1.f); fx_fs();
        fx_chk("ao");
    }
    /* 4) lượt chính: PBR vào HDR; độ sâu đã có nên chỉ tô điểm ảnh nhìn thấy (không vẽ thừa) */
    glBindFramebuffer(0x8D40, FX.mfbo); glViewport(0, 0, w, h);
    { static const GLe b[3] = {0x8CE0, 0x8CE1, 0}; glDrawBuffers(3, b); }
    glEnable(0x0B71); glDepthFunc(0x0203); glDepthMask(0);
    p = FX.pbr; glUseProgram(p); fx_cam(p, x0, y0, w, h); set_lights(p); glUniform1f(UL(p, "uTime"), fx_time);
    glUniform1f(UL(p, "uCloud"), lt.nosun ? 0.f : lt.cloud); glUniform1f(UL(p, "uFogH"), fogh); glUniform1f(UL(p, "uMist"), hasw ? 1.f : 0.f);
    glUniform3f(UL(p, "uSunC"), pt_sunc[0], pt_sunc[1], pt_sunc[2]);
    { float fc[3]; for (int c = 0; c < 3; c++) fc[c] = powf(sk_fogc[c] / 255.f, 2.2f); glUniform3f(UL(p, "uFogC"), fc[0], fc[1], fc[2]); }
    glUniform3fv(UL(p, "uSH"), 9, &fx_sh[0][0]); glUniform1f(UL(p, "uEnvK"), 1.f);
    fx_unit(3, G.ptex); fx_unit(1, G.stex); fx_unit(4, G.envtex); fx_unit(5, FX.t_ao[0]); glActiveTexture(0x84C0);
    glUniform1i(UL(p, "uTex"), 0); glUniform1i(UL(p, "uSm"), 1); glUniform1i(UL(p, "uNrm"), 2); glUniform1i(UL(p, "uPS"), 3); glUniform1i(UL(p, "uEnv"), 4); glUniform1i(UL(p, "uAO"), 5);
    glUniform1i(UL(p, "uAOon"), aoOn); glUniform1i(UL(p, "uNPS"), nps);
    glUniform1i(UL(p, "uSmOn"), sm->on); glUniform3f(UL(p, "uSmC"), sm->c[0], sm->c[1], sm->c[2]);
    glUniform3f(UL(p, "uSmRt"), sm->rt[0], sm->rt[1], sm->rt[2]); glUniform3f(UL(p, "uSmUp"), sm->up[0], sm->up[1], sm->up[2]); glUniform1f(UL(p, "uSmK"), sm->k); glUniform1f(UL(p, "uSmR"), sm->R);
    dro_filter = 1; glUniform1i(UL(p, "uIdOnly"), 0); draw_objs(p, 0);
    if (hasw) {   /* nước chỉ ghi id (để bấm chọn được), màu của nước vẽ ở lượt riêng sau khi đã có ảnh phần đặc */
        static const GLe bi[3] = {0, 0x8CE1, 0}; glDrawBuffers(3, bi); glUniform1i(UL(p, "uIdOnly"), 1); dro_filter = 2; draw_objs(p, 0); glUniform1i(UL(p, "uIdOnly"), 0);
    }
    dro_filter = 0; glDepthMask(1); fx_chk("main");
    /* 5) giải MSAA màu HDR + id (id đọc về bộ đệm chọn vật như đường cũ) */
    glBindFramebuffer(0x8CA8, FX.mfbo); glBindFramebuffer(0x8CA9, FX.rsfbo);
    { static const GLe b[2] = {0x8CE0, 0}; glReadBuffer(0x8CE0); glDrawBuffers(2, b); glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, 0x4000, 0x2600); }
    { static const GLe two[2] = {0x8CE0, 0x8CE1}; glDrawBuffers(2, two); }
    glBindFramebuffer(0x8CA9, G.rfbo);
    { static const GLe b[2] = {0, 0x8CE1}; glReadBuffer(0x8CE1); glDrawBuffers(2, b); glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, 0x4000, 0x2600); }
    { static const GLe two[2] = {0x8CE0, 0x8CE1}; glDrawBuffers(2, two); }
    glBindFramebuffer(0x8CA8, G.rfbo); glPixelStorei(0x0D02, W); glReadBuffer(0x8CE1); glReadPixels(0, 0, w, h, 0x8D94, 0x1404, ib + (size_t)y0 * W + x0); glPixelStorei(0x0D02, 0);
    fx_chk("resolve color/id");
    glDisable(0x0B71); glDisable(0x0BE2);
    /* 6) SSR + giải nén HDR (Karis) */
    p = FX.ssr; fx_target(FX.curfbo, w, h); glUseProgram(p); fx_cam(p, x0, y0, w, h);
    fx_unit(0, FX.t_hdr); fx_unit(1, FX.t_dep); fx_unit(2, FX.t_nrm); fx_unit(3, G.envtex);
    glUniform1i(UL(p, "uHdr"), 0); glUniform1i(UL(p, "uDep"), 1); glUniform1i(UL(p, "uNrm"), 2); glUniform1i(UL(p, "uEnv"), 3);
    glUniform1i(UL(p, "uOn"), fxc.ssr && q && lt.spec); glUniform1f(UL(p, "uAmb"), lt.amb); glUniform1f(UL(p, "uEnvK"), 1.f); fx_fs(); fx_chk("ssr");
    GLu accsrc = FX.t_cur;
    if (hasw) {   /* lượt nước: chép ảnh phần đặc rồi vẽ mặt nước lên trên, mặt nước tự đọc ảnh + độ sâu để khúc xạ / hấp thụ / phản chiếu */
        glBindFramebuffer(0x8CA8, FX.curfbo); glBindFramebuffer(0x8CA9, FX.watfbo); { static const GLe b1[1] = {0x8CE0}; glReadBuffer(0x8CE0); glDrawBuffers(1, b1); }
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, 0x4000, 0x2600);
        fx_target(FX.watfbo, w, h); glDisable(0x0B71); glDisable(0x0BE2);
        p = FX.water; glUseProgram(p); fx_cam(p, x0, y0, w, h); set_lights(p); glUniform1f(UL(p, "uTime"), fx_time);
        glUniform1f(UL(p, "uCloud"), lt.nosun ? 0.f : lt.cloud); glUniform1f(UL(p, "uFogH"), fogh); glUniform1f(UL(p, "uMist"), 1.f);
        glUniform3f(UL(p, "uSunC"), pt_sunc[0], pt_sunc[1], pt_sunc[2]);
        { float fc[3]; for (int c = 0; c < 3; c++) fc[c] = powf(sk_fogc[c] / 255.f, 2.2f); glUniform3f(UL(p, "uFogC"), fc[0], fc[1], fc[2]); }
        glUniform3fv(UL(p, "uSH"), 9, &fx_sh[0][0]); glUniform1f(UL(p, "uEnvK"), 1.f);
        fx_unit(1, G.stex); fx_unit(2, FX.t_cur); fx_unit(3, FX.t_dep); fx_unit(4, G.envtex); glActiveTexture(0x84C0);
        glUniform1i(UL(p, "uTex"), 0); glUniform1i(UL(p, "uSm"), 1); glUniform1i(UL(p, "uCur"), 2); glUniform1i(UL(p, "uDep"), 3); glUniform1i(UL(p, "uEnv"), 4);
        glUniform1i(UL(p, "uSmOn"), sm->on); glUniform3f(UL(p, "uSmC"), sm->c[0], sm->c[1], sm->c[2]);
        glUniform3f(UL(p, "uSmRt"), sm->rt[0], sm->rt[1], sm->rt[2]); glUniform3f(UL(p, "uSmUp"), sm->up[0], sm->up[1], sm->up[2]); glUniform1f(UL(p, "uSmK"), sm->k); glUniform1f(UL(p, "uSmR"), sm->R);
        dro_filter = 2; draw_objs(p, 0); dro_filter = 0; accsrc = FX.t_wat; fx_chk("water");
    }
    if (fxc.dof && q) {   /* xoá phông: lấy nét vào vật đang chọn, không có thì vào điểm giữa màn hình */
        float fd = 0; if (sc.sel >= 0 && sc.sel < sc.n && vis[sc.sel]) { float o0[3] = {0, 0, 0}, wv[3]; m4_pt(&wm[sc.sel], o0, wv); fd = (wv[0] - cam.ex) * cam.fx + (wv[1] - cam.ey) * cam.fy + (wv[2] - cam.ez) * cam.fz; }
        if (fd < .3f) fd = 0;
        p = FX.dof; fx_target(FX.doffbo, w, h); glUseProgram(p); fx_cam(p, x0, y0, w, h); fx_unit(0, accsrc); fx_unit(1, FX.t_dep); glUniform1i(UL(p, "uCur"), 0); glUniform1i(UL(p, "uDep"), 1);
        glUniform1f(UL(p, "uFocus"), fd > 0 ? fd : (R > 1 ? R * 1.2f : 6.f)); glUniform1f(UL(p, "uA"), getenv("GK_DOFA") ? (float)atof(getenv("GK_DOFA")) : .28f); glUniform1f(UL(p, "uFrame"), (float)n); fx_fs(); accsrc = FX.t_dof; fx_chk("dof");
    }
    /* 7) gom mẫu theo thời gian (trung bình các khung lệch dưới điểm ảnh) */
    int nw = n < FX_ACC_MAX ? n : FX_ACC_MAX; int dst = FX.hist ^ 1;
    p = FX.acc; fx_target(FX.accfbo[dst], w, h); glUseProgram(p); fx_unit(0, accsrc); fx_unit(1, FX.t_acc[FX.hist]); glUniform1i(UL(p, "uCur"), 0); glUniform1i(UL(p, "uHist"), 1);
    glUniform1f(UL(p, "uW"), 1.f / (float)(nw + 1)); fx_fs();
    glBindTexture(0x0DE1, FX.t_acc[dst]); glActiveTexture(0x84C0); fx_unit(0, FX.t_acc[dst]); glGenerateMipmap(0x0DE1); FX.hist = dst; fx_chk("accumulate");
    /* 8) phơi sáng tự động (GPU) */
    { double nt = now_ms(); float dt = FX.t_last > 0 ? (float)((nt - FX.t_last) / 1000.0) : 1.f; FX.t_last = nt; if (dt > .25f) dt = .25f; if (dt < 0) dt = 0;
      int init = !FX.ex_init || !ov_on || (n == 0 && dt >= .25f); FX.ex_init = 1;
      p = FX.ex; fx_target(FX.exfbo[FX.ex_cur ^ 1], 1, 1); glUseProgram(p); fx_unit(0, FX.t_acc[FX.hist]); fx_unit(1, FX.t_ex[FX.ex_cur]); glUniform1i(UL(p, "uAcc"), 0); glUniform1i(UL(p, "uPrev"), 1);
      glUniform1f(UL(p, "uDt"), dt); glUniform1f(UL(p, "uAuto"), fxc.aexp ? 1.f : 0.f); glUniform1i(UL(p, "uInit"), init); fx_fs(); FX.ex_cur ^= 1; fx_chk("exposure"); }
    /* 9) bloom: xuống 5 mức rồi lên lại cộng dồn */
    if (fxc.bloom) {
        p = FX.bd; glUseProgram(p); glUniform1i(UL(p, "uIn"), 0);
        for (int i = 0; i < FX_NB; i++) {
            int sw = i ? FX.bw[i - 1] : w, sh = i ? FX.bh[i - 1] : h; fx_target(FX.bfbo[i], FX.bw[i], FX.bh[i]); fx_unit(0, i ? FX.t_b[i - 1] : FX.t_acc[FX.hist]);
            glUniform2f(UL(p, "uTexel"), 1.f / sw, 1.f / sh); glUniform2f(UL(p, "uInv"), 1.f / FX.bw[i], 1.f / FX.bh[i]); glUniform1i(UL(p, "uFirst"), i == 0); fx_fs();
        }
        p = FX.bu; glUseProgram(p); glUniform1i(UL(p, "uIn"), 0); glEnable(0x0BE2); glBlendFunc(1, 1);
        for (int i = FX_NB - 1; i >= 1; i--) {
            fx_target(FX.bfbo[i - 1], FX.bw[i - 1], FX.bh[i - 1]); fx_unit(0, FX.t_b[i]);
            glUniform2f(UL(p, "uTexel"), 1.f / FX.bw[i], 1.f / FX.bh[i]); glUniform2f(UL(p, "uInv"), 1.f / FX.bw[i - 1], 1.f / FX.bh[i - 1]); glUniform1f(UL(p, "uW"), .85f); fx_fs();
        }
        glDisable(0x0BE2); fx_chk("bloom");
    }
    /* 10) ghép cuối */
    p = FX.comp; fx_target(FX.foutfbo, w, h); glUseProgram(p);
    fx_unit(0, FX.t_acc[FX.hist]); fx_unit(1, FX.t_b[0]); fx_unit(2, FX.t_ex[FX.ex_cur]); glUniform1i(UL(p, "uAcc"), 0); glUniform1i(UL(p, "uBloom"), 1); glUniform1i(UL(p, "uExp"), 2);
    glUniform2f(UL(p, "uSz"), (float)w, (float)h); glUniform1f(UL(p, "uBloomK"), fxc.bloom ? .075f : 0.f); glUniform1f(UL(p, "uEV"), fxc.ev);
    { const float *lp = LOOKP[fxc.look & 3]; glUniform1f(UL(p, "uCon"), lp[0]); glUniform1f(UL(p, "uSat"), lp[1]); glUniform3f(UL(p, "uST"), lp[2], lp[3], lp[4]); glUniform3f(UL(p, "uHT"), lp[5], lp[6], lp[7]); }
    { float sv[3] = {Ld[0] * cam.rx + Ld[1] * cam.ry + Ld[2] * cam.rz, Ld[0] * cam.ux + Ld[1] * cam.uy + Ld[2] * cam.uz, Ld[0] * cam.fx + Ld[1] * cam.fy + Ld[2] * cam.fz};
      float shaft = 0, su = .5f, sv2 = .5f;
      if (fxc.shafts && !lt.nosun && Ld[1] > .02f && sv[2] > .05f) {
          float nx = sv[0] * (2 * cam.fpx / w) / sv[2] + 2.f * (cam.cx - x0) / w - 1 + fx_jx, ny = -sv[1] * (2 * cam.fpx / h) / sv[2] + 2.f * (cam.cy - y0) / h - 1 + fx_jy;
          su = nx * .5f + .5f; sv2 = ny * .5f + .5f; float el = (Ld[1] - .02f) / .23f, fw = (sv[2] - .05f) / .35f; if (el > 1) el = 1; if (fw > 1) fw = 1;
          shaft = .28f * el * el * (3 - 2 * el) * fw * (q ? 1.f : .6f); }
      glUniform2f(UL(p, "uSun"), su, sv2); glUniform1f(UL(p, "uShaft"), shaft); glUniform1f(UL(p, "uFlare"), shaft * 2.0f); glUniform3f(UL(p, "uSunC"), pt_sunc[0], pt_sunc[1], pt_sunc[2]); }
    fx_fs(); fx_chk("composite");
    glActiveTexture(0x84C0); glBindTexture(0x0DE1, 0);
}
/* Đường FX: trả về 1 nếu đã vẽ (kết quả ở FX.foutfbo). Đứng yên: mỗi lần gọi thêm một khung lệch dưới điểm ảnh cho tới FX_ACC_MAX. */
static int fx_raster(int x0, int y0, int w, int h) {
    if (!fx_alloc(w, h)) return 0;
    fx_time = ptime;
    int q = !(ov_on && g_interact); { static int lowq = -1; if (lowq < 0) lowq = getenv("GK_FXLOW") != NULL; if (lowq) q = 0; }   /* GK_FXLOW=1: thử đường nhẹ (lúc đang xoay) */ unsigned long long sig = fx_sig(w, h, q);
    if (sig != FX.sig) { FX.sig = sig; FX.n = 0; }
    SMap sm = sm_pass(); int nps = lt.shadows && G.pprog ? (npl < NPS ? npl : NPS) : 0; if (nps) point_shadows();
    int frames = 1;
    if (!ov_on) { const char *e = getenv("GK_FXN"); frames = e ? atoi(e) : 12; if (frames < 1) frames = 1; if (frames > 64) frames = 64; FX.n = 0; }
    Fx keep = fxc; { static int mask = -1; if (mask < 0) { const char *e = getenv("GK_FXMASK"); mask = e ? atoi(e) : 0; }   /* GK_FXMASK: gỡ lỗi, 1 tắt SSR, 2 tắt AO, 4 tắt tia sáng, 8 tắt bloom */
        if (mask & 1) fxc.ssr = 0; if (mask & 2) fxc.ao = 0; if (mask & 4) fxc.shafts = 0; if (mask & 8) fxc.bloom = 0; }
    for (int k = 0; k < frames; k++) { fx_frame(x0, y0, w, h, FX.n, q, &sm, nps); if (FX.n < 1 << 20) FX.n++; }
    fxc = keep;
    glDepthMask(1); fx_used = 1;
    g_pt_pending = ov_on && q && FX.n < FX_ACC_MAX;   /* còn gom mẫu: xin vẽ tiếp khung sau */
    return 1;
}
