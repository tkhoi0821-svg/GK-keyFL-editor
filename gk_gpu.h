/* GK KeyFL Editor - khung nhìn 3D bằng GPU (OpenGL 3.3 core): raster + path tracing.
 * Được include giữa gk_editor.c (dùng chung biến cảnh). Không cần header/thư viện GL khi build:
 * hàm GL được nạp lúc chạy (SDL khi có cửa sổ, EGL surfaceless khi chạy dòng lệnh).
 * Kết quả vẽ vào FBO rồi đọc về fb/ib, nên giao diện, gizmo, chọn đối tượng, xuất PNG giữ nguyên. */
#include <dlfcn.h>
#include <stddef.h>

typedef unsigned int GLu; typedef int GLi; typedef unsigned int GLe; typedef float GLf; typedef char GLc;
#define GLF(ret, name, args) static ret (*gl##name) args;
#define GL_LIST \
    GLF(const unsigned char *, GetString, (GLe)) GLF(void, GetIntegerv, (GLe, GLi *)) GLF(GLe, GetError, (void)) \
    GLF(void, Enable, (GLe)) GLF(void, Disable, (GLe)) GLF(void, Viewport, (GLi, GLi, GLi, GLi)) GLF(void, BlendFunc, (GLe, GLe)) \
    GLF(void, DepthFunc, (GLe)) GLF(void, ClearBufferfv, (GLe, GLi, const GLf *)) GLF(void, ClearBufferiv, (GLe, GLi, const GLi *)) \
    GLF(void, GenFramebuffers, (GLi, GLu *)) GLF(void, BindFramebuffer, (GLe, GLu)) GLF(void, DeleteFramebuffers, (GLi, const GLu *)) \
    GLF(GLe, CheckFramebufferStatus, (GLe)) GLF(void, GenRenderbuffers, (GLi, GLu *)) GLF(void, BindRenderbuffer, (GLe, GLu)) \
    GLF(void, DeleteRenderbuffers, (GLi, const GLu *)) GLF(void, RenderbufferStorageMultisample, (GLe, GLi, GLe, GLi, GLi)) \
    GLF(void, FramebufferRenderbuffer, (GLe, GLe, GLe, GLu)) GLF(void, FramebufferTexture2D, (GLe, GLe, GLe, GLu, GLi)) \
    GLF(void, BlitFramebuffer, (GLi, GLi, GLi, GLi, GLi, GLi, GLi, GLi, GLu, GLe)) GLF(void, DrawBuffers, (GLi, const GLe *)) \
    GLF(void, ReadBuffer, (GLe)) GLF(void, ReadPixels, (GLi, GLi, GLi, GLi, GLe, GLe, void *)) GLF(void, PixelStorei, (GLe, GLi)) \
    GLF(void, GenTextures, (GLi, GLu *)) GLF(void, DeleteTextures, (GLi, const GLu *)) GLF(void, ActiveTexture, (GLe)) \
    GLF(void, BindTexture, (GLe, GLu)) GLF(void, TexImage2D, (GLe, GLi, GLi, GLi, GLi, GLi, GLe, GLe, const void *)) \
    GLF(void, TexImage3D, (GLe, GLi, GLi, GLi, GLi, GLi, GLi, GLe, GLe, const void *)) \
    GLF(void, TexSubImage3D, (GLe, GLi, GLi, GLi, GLi, GLi, GLi, GLi, GLe, GLe, const void *)) \
    GLF(void, TexParameteri, (GLe, GLe, GLi)) GLF(void, TexBuffer, (GLe, GLe, GLu)) \
    GLF(void, GenBuffers, (GLi, GLu *)) GLF(void, DeleteBuffers, (GLi, const GLu *)) GLF(void, BindBuffer, (GLe, GLu)) \
    GLF(void, BufferData, (GLe, ptrdiff_t, const void *, GLe)) GLF(void, GenVertexArrays, (GLi, GLu *)) \
    GLF(void, DeleteVertexArrays, (GLi, const GLu *)) GLF(void, BindVertexArray, (GLu)) GLF(void, EnableVertexAttribArray, (GLu)) \
    GLF(void, VertexAttribPointer, (GLu, GLi, GLe, unsigned char, GLi, const void *)) GLF(void, DrawArrays, (GLe, GLi, GLi)) \
    GLF(GLu, CreateShader, (GLe)) GLF(void, ShaderSource, (GLu, GLi, const GLc *const *, const GLi *)) GLF(void, CompileShader, (GLu)) \
    GLF(void, GetShaderiv, (GLu, GLe, GLi *)) GLF(void, GetShaderInfoLog, (GLu, GLi, GLi *, GLc *)) GLF(void, DeleteShader, (GLu)) \
    GLF(GLu, CreateProgram, (void)) GLF(void, AttachShader, (GLu, GLu)) GLF(void, LinkProgram, (GLu)) GLF(void, GetProgramiv, (GLu, GLe, GLi *)) \
    GLF(void, GetProgramInfoLog, (GLu, GLi, GLi *, GLc *)) GLF(void, UseProgram, (GLu)) GLF(GLi, GetUniformLocation, (GLu, const GLc *)) \
    GLF(void, Uniform1i, (GLi, GLi)) GLF(void, Uniform1ui, (GLi, GLu)) GLF(void, Uniform1f, (GLi, GLf)) \
    GLF(void, Uniform3f, (GLi, GLf, GLf, GLf)) GLF(void, Uniform4f, (GLi, GLf, GLf, GLf, GLf)) \
    GLF(void, Uniform3fv, (GLi, GLi, const GLf *)) GLF(void, Uniform4fv, (GLi, GLi, const GLf *)) \
    GLF(void, UniformMatrix4fv, (GLi, GLi, unsigned char, const GLf *)) GLF(void, Finish, (void)) \
    GLF(void, DepthMask, (unsigned char)) GLF(void, GenerateMipmap, (GLe)) GLF(void, Uniform2f, (GLi, GLf, GLf))
GL_LIST
#undef GLF

#define GSMS 2048            /* cạnh bản đồ bóng mặt trời */
#define SMS_F "2048.0"
#define SMS_I "2048"
#define SMS_H "1024.0"
static int dro_filter;   /* draw_objs: 0 tất cả, 1 chỉ vật đặc (bỏ nước), 2 chỉ nước */
static float fx_jx, fx_jy, fx_time;   /* fx_time: giờ trên timeline (sóng nước) */   /* lệch dưới điểm ảnh (đơn vị NDC) để gom mẫu khi đứng yên; 0 = không lệch */
enum { R_CPU, R_GPU, R_PT, R_N };
static int g_interact;   /* khai báo trước; định nghĩa đầy đủ ở gk_editor.c */
static const char *RNAME[R_N] = {"CPU", "GPU", "Path trace"};
static int g_render = R_CPU, g_pt_pending, g_pt_n, g_denoise = 1;
#define PT_MAX 512          /* số mẫu tối đa khi đứng yên */
#define PT_TEXS 512         /* cạnh texture trong bộ path tracing */
#define NPS 4               /* số đèn điểm đổ bóng trong chế độ GPU */
#define PSZ 512             /* cạnh một mặt cube bóng */

static struct {
    int state;              /* 0 chưa khởi tạo, 1 dùng được, -1 hỏng */
    int soft, samples, max_tbo, max_layers; char name[96], why[160];
    GLu prog, sprog, ptprog, dnprog, vao0;
    GLu fbo, rb_col, rb_id, rb_dep, rfbo, rcol, rid;  int fw, fh;
    GLu sfbo, stex;
    GLu pprog, pfbo, ptex; unsigned long long pl_sig;
    GLu acc_fbo, acc_tex, gn_tex, alb_tex, out_fbo, out_tex, dn_fbo[2], dn_tex[2]; int aw, ah;
    struct { GLu vao, vbo; int first[MAXSLOT], count[MAXSLOT], ns; } m[NMESHES]; unsigned mgen;
    GLu tex[MAXTEX]; const u32 *texsrc[MAXTEX];
    GLu tbuf[2], ttex[2], arr, envtex; unsigned long long geo_sig, view_sig, arr_sig, env_sig, ras_sig; int ntri;
    u32 *pix; size_t npix;
} G;

#ifdef GK_SDL3
static SDL_Window *gpu_win; static SDL_GLContext gpu_ctx;
#endif
static void *egl_dpy, *egl_ctx; static int (*egl_current)(void *, void *, void *, void *);
static void *(*gpu_getproc)(const char *);
#ifdef GK_SDL3
static void *sdl_proc(const char *n) { return (void *)SDL_GL_GetProcAddress(n); }
#endif

static int gpu_fail(const char *why) { snprintf(G.why, sizeof G.why, "%s", why); G.state = -1; fprintf(stderr, "GPU: %s -> dung CPU\n", why); return 0; }

static int ctx_egl(void) {
    void *h = dlopen("libEGL.so.1", RTLD_NOW | RTLD_GLOBAL); if (!h) return gpu_fail("khong co libEGL");
    void *(*getproc)(const char *); *(void **)&getproc = dlsym(h, "eglGetProcAddress");
    void *(*getdpy)(void *); *(void **)&getdpy = dlsym(h, "eglGetDisplay");
    int (*init)(void *, int *, int *); *(void **)&init = dlsym(h, "eglInitialize");
    int (*bindapi)(unsigned); *(void **)&bindapi = dlsym(h, "eglBindAPI");
    int (*choose)(void *, const int *, void **, int, int *); *(void **)&choose = dlsym(h, "eglChooseConfig");
    void *(*mkctx)(void *, void *, void *, const int *); *(void **)&mkctx = dlsym(h, "eglCreateContext");
    *(void **)&egl_current = dlsym(h, "eglMakeCurrent");
    if (!getproc || !getdpy || !init || !bindapi || !choose || !mkctx || !egl_current) return gpu_fail("EGL thieu ham");
    void *(*platdpy)(unsigned, void *, const int *); *(void **)&platdpy = getproc("eglGetPlatformDisplayEXT");
    void *d = platdpy ? platdpy(0x31DD /* SURFACELESS_MESA */, NULL, NULL) : NULL;
    if (!d || !init(d, NULL, NULL)) { d = getdpy(NULL); if (!d || !init(d, NULL, NULL)) return gpu_fail("khong mo duoc EGL display"); }
    static const int cfga[] = {0x3040 /* RENDERABLE_TYPE */, 0x0008 /* OPENGL_BIT */, 0x3033 /* SURFACE_TYPE */, 0, 0x3038};
    static const int ctxa[] = {0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038};
    void *cfg = NULL; int n = 0;
    if (!bindapi(0x30A2) || !choose(d, cfga, &cfg, 1, &n) || n < 1) return gpu_fail("EGL khong ho tro OpenGL");
    void *c = mkctx(d, cfg, NULL, ctxa); if (!c || !egl_current(d, NULL, NULL, c)) return gpu_fail("khong tao duoc OpenGL 3.3");
    egl_dpy = d; egl_ctx = c; gpu_getproc = getproc; return 1;
}
static int ctx_create(void) {
#ifdef GK_SDL3
    if (SDL_WasInit(SDL_INIT_VIDEO)) {
        SDL_GL_ResetAttributes(); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        gpu_win = SDL_CreateWindow("gk-gpu", 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        gpu_ctx = gpu_win ? SDL_GL_CreateContext(gpu_win) : NULL;
        SDL_GL_ResetAttributes();
        if (!gpu_ctx) { if (gpu_win) SDL_DestroyWindow(gpu_win); gpu_win = NULL; return gpu_fail(SDL_GetError()); }
        gpu_getproc = sdl_proc; return 1;
    }
#endif
    return ctx_egl();
}
static int ctx_current(void) {
#ifdef GK_SDL3
    if (gpu_ctx) return SDL_GL_MakeCurrent(gpu_win, gpu_ctx);
#endif
    return egl_current(egl_dpy, NULL, NULL, egl_ctx);
}

/* ---------------- shader ---------------- */
#define GLSL_HEAD "#version 330 core\n"
static const char *VS_SCENE = GLSL_HEAD
"layout(location=0) in vec3 aP; layout(location=1) in vec3 aN; layout(location=2) in vec2 aUV;\n"
"uniform mat4 uM; uniform vec3 uEye,uR,uU,uF; uniform vec4 uProj; uniform int uSway; uniform float uTime;\n"
"out vec3 wp; out vec3 wn; out vec2 uv; out float vz;\n"
"invariant gl_Position;\n"
"void main(){ vec4 w=uM*vec4(aP,1.0); if(uSway==1){ float wt=aUV.y; w.xz+=vec2(sin(uTime*1.7+w.x*0.9+w.z*0.6),cos(uTime*1.3+w.z*0.8-w.x*0.4))*(0.16*wt*wt); } wp=w.xyz; wn=transpose(inverse(mat3(uM)))*aN;   /* ma trận pháp tuyến đúng cho vật co giãn không đều (địa hình, sàn, cột) */ uv=aUV; vec3 d=wp-uEye; vec3 v=vec3(dot(d,uR),dot(d,uU),dot(d,uF)); vz=v.z;\n"
"  const float n=0.1, f=5000.0;\n"
"  gl_Position=vec4(v.x*uProj.x+v.z*uProj.z, -v.y*uProj.y+v.z*uProj.w, v.z*(f+n)/(f-n)-2.0*f*n/(f-n), v.z); }\n";
static const char *FS_SCENE = GLSL_HEAD
"in vec3 wp; in vec3 wn; in vec2 uv; in float vz;\n"
"layout(location=0) out vec4 oC; layout(location=1) out int oId;\n"
"uniform vec3 uCol,uEye,uLd; uniform float uSpec,uEmit,uInten,uAmb,uFogS,uFogW; uniform int uId,uPlane,uHasTex,uCut,uSpecOn,uFog,uNPL;\n"
"uniform sampler2D uTex; uniform sampler2D uSm; uniform int uSmOn,uSmSt; uniform vec3 uSmC,uSmRt,uSmUp; uniform float uSmK,uSmR;\n"
"uniform vec4 uPLp[8]; uniform vec4 uPLc[8];\n"
"uniform sampler2D uNrm; uniform int uHasNrm; uniform sampler2D uPS; uniform int uNPS;\n"
"const vec3 FF[6]=vec3[6](vec3(1,0,0),vec3(-1,0,0),vec3(0,1,0),vec3(0,-1,0),vec3(0,0,1),vec3(0,0,-1));\n"
"const vec3 FR[6]=vec3[6](vec3(0,0,1),vec3(0,0,1),vec3(1,0,0),vec3(1,0,0),vec3(1,0,0),vec3(1,0,0));\n"
"const vec3 FU[6]=vec3[6](vec3(0,1,0),vec3(0,1,0),vec3(0,0,1),vec3(0,0,1),vec3(0,1,0),vec3(0,1,0));\n"
"float pointShadow(int q,vec3 P,float nd){ vec3 v=P-uPLp[q].xyz; vec3 a=abs(v); int f=a.x>=a.y&&a.x>=a.z?(v.x>0.0?0:1):a.y>=a.z?(v.y>0.0?2:3):(v.z>0.0?4:5);\n"
"  float z=dot(v,FF[f]); vec2 uv=vec2(dot(v,FR[f]),dot(v,FU[f]))/z*(508.0/512.0)*0.5+0.5; ivec2 c=ivec2(uv*512.0), o=ivec2(f*512,q*512);\n"
"  float d=length(v)/uPLp[q].w, bias=(0.012+0.04*(1.0-nd)+length(v)*0.006)/uPLp[q].w, lit=0.0;\n"
"  for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++) lit+=d-bias<=texelFetch(uPS,o+clamp(c+ivec2(i,j),ivec2(0),ivec2(511)),0).r?1.0:0.0;\n"
"  return lit/9.0; }\n"
"float shadowAt(vec3 P,float nl){ if(uSmOn==0) return 1.0; vec3 d=P-uSmC; const float S=" SMS_F ";\n"
"  float u=dot(d,uSmRt)*uSmK+S*0.5, v=dot(d,uSmUp)*uSmK+S*0.5, dl=dot(d,uLd); int iu=int(u), iv=int(v), st=uSmSt, m=2*st+1;\n"
"  if(iu<m||iv<m||iu>=" SMS_I "-m||iv>=" SMS_I "-m) return 1.0; float bias=0.015+0.05*(1.0-nl)+float(st)/uSmK*1.5; float lit=0.0;\n"
"  for(int j=-2;j<=2;j++) for(int i=-2;i<=2;i++){ float z=texelFetch(uSm,ivec2(iu+i*st,iv+j*st),0).r;\n"
"    if(z>=0.99999 || (0.5-z)*2.0*uSmR<=dl+bias) lit+=1.0; }\n"
"  float f=lit/25.0; return f*f*(3.0-2.0*f); }\n"
"void main(){ vec3 base=uCol;\n"
"  if(uHasTex==1){ vec4 t=texture(uTex,vec2(uv.x,1.0-uv.y)); if(uCut==1&&t.a<0.5) discard; base*=t.rgb*t.rgb; }\n"
"  vec3 N; if(dot(wn,wn)<1e-12){ N=normalize(cross(dFdx(wp),dFdy(wp))); if(dot(N,uEye-wp)<0.0) N=-N; } else N=normalize(wn);\n"
"  if(uHasNrm==1){ vec3 p1=dFdx(wp), p2=dFdy(wp); vec2 u1=dFdx(uv), u2=dFdy(uv); vec3 a=cross(p2,N), b=cross(N,p1); float s=sign(dot(p1,a));\n"
"    vec3 T=(a*u1.x+b*u2.x)*s, B=(a*u1.y+b*u2.y)*s; float m=max(dot(T,T),dot(B,B));\n"
"    if(m>1e-20){ vec3 t=texture(uNrm,vec2(uv.x,1.0-uv.y)).xyz*2.0-1.0; float k=inversesqrt(m); N=normalize(T*k*t.x+B*k*t.y+N*t.z); } }\n"
"  vec3 LC=vec3(1.0,0.95,0.85); float d=max(dot(N,uLd),0.0), hemi=N.y*0.5+0.5, shd=d>0.0?shadowAt(wp,d):1.0;\n"
"  vec3 amb=uAmb*vec3(0.45+0.15*hemi,0.40+0.32*hemi,0.35+0.60*hemi);\n"
"  if(uPlane==1 && ((int(floor(wp.x))+int(floor(wp.z)))&1)!=0) base*=0.78;\n"
"  float sp=0.0; vec3 V=normalize(uEye-wp);\n"
"  if(uSpec>0.0&&uSpecOn==1&&d>0.0){ float nh=dot(N,normalize(uLd+V)); if(nh>0.0) sp=pow(nh,36.0)*uSpec*uInten*shd; }\n"
"  vec3 pl=vec3(0), plsp=vec3(0);\n"
"  for(int q=0;q<uNPL;q++){ vec3 L=uPLp[q].xyz-wp; float dd=length(L); if(dd>=uPLp[q].w||dd<1e-5) continue; float a=1.0-dd/uPLp[q].w; a*=a*uPLc[q].w; L/=dd;\n"
"    float nd=dot(N,L); if(nd<=0.0) continue; if(q<uNPS){ a*=pointShadow(q,wp,nd); } pl+=uPLc[q].rgb*nd*a;\n"
"    if(uSpec>0.0&&uSpecOn==1){ float nh=dot(N,normalize(L+V)); if(nh>0.0) plsp+=uPLc[q].rgb*pow(nh,16.0)*uSpec*a*0.6; } }\n"
"  vec3 c=base*(amb+uInten*d*shd*LC+pl+uEmit)+sp*LC+plsp; c=sqrt(min(c,vec3(1.0)));\n"
"  if(uFog==1){ float f=(vz-uFogS)/uFogW; if(f>0.0){ f=min(f,1.0)*0.9; c=mix(c,vec3(71,84,107)/255.0,f); } }\n"
"  oC=vec4(c,1.0); oId=uId; }\n";
static const char *VS_SHADOW = GLSL_HEAD
"layout(location=0) in vec3 aP; uniform mat4 uM; uniform vec3 uSmC,uSmRt,uSmUp,uLd; uniform float uSmK,uSmR;\n"
"void main(){ vec3 d=(uM*vec4(aP,1.0)).xyz-uSmC; gl_Position=vec4(dot(d,uSmRt)*uSmK/" SMS_H ", dot(d,uSmUp)*uSmK/" SMS_H ", -dot(d,uLd)/uSmR, 1.0); }\n";
static const char *FS_SHADOW = GLSL_HEAD "void main(){}\n";
static const char *VS_POINT = GLSL_HEAD
"layout(location=0) in vec3 aP; uniform mat4 uM; uniform vec3 uL,uF,uR,uU; out vec3 v;\n"
"void main(){ v=(uM*vec4(aP,1.0)).xyz-uL; float z=dot(v,uF); const float n=0.02, f=1000.0, s=508.0/512.0;\n"
"  gl_Position=vec4(dot(v,uR)*s, dot(v,uU)*s, z*(f+n)/(f-n)-2.0*f*n/(f-n), z); }\n";
static const char *FS_POINT = GLSL_HEAD "in vec3 v; uniform float uRange; void main(){ gl_FragDepth=min(length(v)/uRange,1.0); }\n";
static const char *VS_FULL = GLSL_HEAD
"void main(){ vec2 p=vec2((gl_VertexID<<1)&2, gl_VertexID&2); gl_Position=vec4(p*2.0-1.0,0.0,1.0); }\n";
static const char *FS_PT = GLSL_HEAD
"layout(location=0) out vec4 o; layout(location=1) out vec4 oN; layout(location=2) out vec4 oA; uniform samplerBuffer uTri,uNode; uniform sampler2DArray uArr; uniform sampler2D uEnv;\n"
"uniform vec3 uEye,uR,uU,uF,uLd,uSunC; uniform vec4 uProj,uSize; uniform uint uSeed;\n"
"uniform float uInten,uAmb,uFogS,uFogW; uniform int uSpecOn,uFog,uNPL,uShadows,uBounces;\n"
"uniform vec4 uPLp[8]; uniform vec4 uPLc[8];\n"
"const float PI=3.14159265;\n"
"uint rs; uint pcg(uint v){ uint s=v*747796405u+2891336453u; uint w=((s>>((s>>28u)+4u))^s)*277803737u; return (w>>22u)^w; }\n"
"float rnd(){ rs=rs*747796405u+2891336453u; uint w=((rs>>((rs>>28u)+4u))^rs)*277803737u; w=(w>>22u)^w; return float(w>>8u)*(1.0/16777216.0); }\n"
"vec2 rnd2(){ float a=rnd(); return vec2(a,rnd()); }\n"
"vec3 sph(vec2 u){ float z=u.x*2.0-1.0, a=u.y*6.2831853, r=sqrt(max(0.0,1.0-z*z)); return vec3(r*cos(a),r*sin(a),z); }\n"
"vec3 rsph(){ return sph(rnd2()); }\n"
"vec2 r2(uint n){ return fract(vec2(0.5)+vec2(0.7548776662,0.5698402910)*float(n)); }\n"
"vec2 hv2(uint h){ return vec2(float(h&65535u),float(h>>16))*(1.0/65536.0); }\n"
"vec3 env(vec3 d){ vec2 uv=vec2(atan(d.z,d.x)*0.15915494+0.5, acos(clamp(d.y,-1.0,1.0))*0.31830989); return textureLod(uEnv,uv,0.0).rgb*uAmb*0.75; }\n"
"vec4 T(int i,int k){ return texelFetch(uTri,i*8+k); }\n"
"float boxHit(int n,vec3 ro,vec3 inv,float tmax){ vec3 a=(texelFetch(uNode,n*2).xyz-ro)*inv, b=(texelFetch(uNode,n*2+1).xyz-ro)*inv;\n"
"  vec3 mn=min(a,b), mx=max(a,b); float t0=max(max(mn.x,mn.y),max(mn.z,0.0)), t1=min(min(mx.x,mx.y),min(mx.z,tmax)); return t0<=t1?t0:1e30; }\n"
"int hitI; float hitT,hitU,hitV;\n"
"bool trace(vec3 ro,vec3 rd,float tmax,bool any){\n"
"  vec3 inv=1.0/mix(rd,vec3(1e-9),vec3(lessThan(abs(rd),vec3(1e-9)))); hitI=-1; hitT=tmax; int st[40]; int sp=0; int n=0;\n"
"  if(boxHit(0,ro,inv,hitT)>=1e30) return false;\n"
"  while(true){ int first=int(texelFetch(uNode,n*2).w), cnt=int(texelFetch(uNode,n*2+1).w);\n"
"    if(cnt>0){ for(int i=first;i<first+cnt;i++){ vec4 a=T(i,0), b=T(i,1), c=T(i,2); vec3 e1=b.xyz-a.xyz, e2=c.xyz-a.xyz, p=cross(rd,e2); float det=dot(e1,p); if(abs(det)<1e-12) continue;\n"
"          float id=1.0/det; vec3 s=ro-a.xyz; float u=dot(s,p)*id; if(u<0.0||u>1.0) continue; vec3 q=cross(s,e1); float v=dot(rd,q)*id; if(v<0.0||u+v>1.0) continue;\n"
"          float t=dot(e2,q)*id; if(t<=1e-5||t>=hitT) continue;\n"
"          vec4 m=T(i,6), m2=T(i,7); if(m.w>=0.0 && mod(floor(m2.z/2.0),2.0)>0.5){ float w=1.0-u-v;\n"
"            vec2 uv=vec2(w*a.w+u*c.w+v*T(i,4).w, w*b.w+u*T(i,3).w+v*T(i,5).w); if(textureLod(uArr,vec3(uv.x,1.0-uv.y,m.w),0.0).a<0.5) continue; }\n"
"          hitI=i; hitT=t; hitU=u; hitV=v; if(any) return true; } }\n"
"    else { float d0=boxHit(first,ro,inv,hitT), d1=boxHit(first+1,ro,inv,hitT);\n"
"      if(d0<1e30||d1<1e30){ int near=d0<=d1?first:first+1, far=d0<=d1?first+1:first; if(max(d0,d1)<1e30 && sp<40) st[sp++]=far; n=near; continue; } }\n"
"    if(sp==0) break; n=st[--sp]; }\n"
"  return hitI>=0; }\n"
"vec3 fres(vec3 F0,float c){ float f=pow(clamp(1.0-c,0.0,1.0),5.0); return F0+(vec3(1.0)-F0)*f; }\n"
"float ggxD(float nh,float a){ float a2=a*a, d=nh*nh*(a2-1.0)+1.0; return a2/(PI*d*d); }\n"
"float smithG(float nl,float nv,float a){ float k=a*0.5; return (nl/(nl*(1.0-k)+k))*(nv/(nv*(1.0-k)+k)); }\n"
"vec3 specBRDF(vec3 N,vec3 V,vec3 l,vec3 F0,float a){ float nl=max(dot(N,l),1e-3), nv=max(dot(N,V),1e-3); vec3 h=normalize(l+V); float nh=max(dot(N,h),0.0), vh=max(dot(V,h),0.0); return fres(F0,vh)*(ggxD(nh,a)*smithG(nl,nv,a)/(4.0*nl*nv)); }\n"
"void onb(vec3 n,out vec3 t,out vec3 bt){ float s=n.z>=0.0?1.0:-1.0, a=-1.0/(s+n.z), c=n.x*n.y*a; t=vec3(1.0+s*n.x*n.x*a,s*c,-s*n.x); bt=vec3(c,s+n.y*n.y*a,-n.y); }\n"
"void main(){\n"
"  uint hp=pcg(uint(gl_FragCoord.x)+pcg(uint(gl_FragCoord.y)+0x1234u)), hq=pcg(hp^0xB5297A4Du), hr=pcg(hq^0x68E31DA4u);\n"
"  vec2 oJ=hv2(hp), oB=hv2(hq), oS=hv2(hr);\n"
"  rs=pcg(hp^(uSeed*2654435761u)); rnd();\n"
"  vec2 px=gl_FragCoord.xy-0.5+fract(oJ+r2(uSeed)); vec2 ndc=px/uSize.xy*2.0-1.0;\n"
"  vec3 rd=normalize(uF+uR*((ndc.x-uProj.z)/uProj.x)-uU*((ndc.y-uProj.w)/uProj.y)), ro=uEye;\n"
"  vec3 L0=vec3(0), L1=vec3(0), thr=vec3(1), gN=vec3(0), gA=vec3(0); float alpha=0.0, depth=0.0; const float AL=0.28;\n"
"  for(int b=0;b<=uBounces;b++){\n"
"    if(!trace(ro,rd,1e30,false)){ if(b>0) L1+=thr*env(rd); break; }\n"
"    int i=hitI; float u=hitU, v=hitV, w=1.0-u-v; vec4 a=T(i,0), bb=T(i,1), c=T(i,2), n0=T(i,3), n1=T(i,4), n2=T(i,5), m=T(i,6), m2=T(i,7);\n"
"    vec3 P=ro+rd*hitT; if(b==0){ alpha=1.0; depth=dot(P-uEye,uF); }\n"
"    vec3 ng=normalize(cross(bb.xyz-a.xyz,c.xyz-a.xyz)); if(dot(ng,rd)>0.0) ng=-ng;\n"
"    vec3 N=w*n0.xyz+u*n1.xyz+v*n2.xyz; if(dot(N,N)<1e-12) N=ng; else { N=normalize(N); if(dot(N,ng)<0.0) N=-N; }\n"
"    vec3 base=m.rgb; float spec=m2.x, emit=m2.y;\n"
"    if(m.w>=0.0){ vec2 uv=vec2(w*a.w+u*c.w+v*n1.w, w*bb.w+u*n0.w+v*n2.w); vec3 tc=textureLod(uArr,vec3(uv.x,1.0-uv.y,m.w),0.0).rgb; base*=tc*tc; }\n"
"    if(mod(m2.z,2.0)>0.5 && ((int(floor(P.x))+int(floor(P.z)))&1)!=0) base*=0.78;\n"
"    if(m2.w>=0.0){ vec2 uv=vec2(w*a.w+u*c.w+v*n1.w, w*bb.w+u*n0.w+v*n2.w); vec2 d1=vec2(c.w-a.w,n0.w-bb.w), d2=vec2(n1.w-a.w,n2.w-bb.w); float det=d1.x*d2.y-d2.x*d1.y;\n"
"      if(abs(det)>1e-12){ vec3 e1=bb.xyz-a.xyz, e2=c.xyz-a.xyz; vec3 T=(e1*d2.y-e2*d1.y)/det, B=(e2*d1.x-e1*d2.x)/det; T-=N*dot(N,T); B-=N*dot(N,B);\n"
"        if(dot(T,T)>1e-20&&dot(B,B)>1e-20){ vec3 t=textureLod(uArr,vec3(uv.x,1.0-uv.y,m2.w),0.0).xyz*2.0-1.0; N=normalize(normalize(T)*t.x+normalize(B)*t.y+N*t.z); } } }\n"
"    if(b==0){ gN=N; gA=base; }\n"
"    vec3 V=-rd; float nv=max(dot(N,V),1e-3);\n"
"    vec3 F0=(uSpecOn==1&&spec>0.0)?vec3(0.04+0.10*min(spec,2.0)):vec3(0.0); vec3 Fv=fres(F0,nv); bool hasS=F0.x>0.0;\n"
"    vec3 O=P+ng*(1e-4+2e-5*hitT); vec3 E=base*emit*2.0; vec3 Dd=vec3(0);\n"
"    vec3 l=normalize(uLd+((b==0)?sph(fract(oS+r2(uSeed+3u))):rsph())*0.03); float d=dot(N,l);\n"
"    if(d>0.0 && uInten>0.0 && (uShadows==0 || !trace(O,l,1e30,true))){ vec3 Li=uSunC*uInten; Dd+=base*(vec3(1.0)-Fv)*(d)*Li; if(hasS) Dd+=specBRDF(N,V,l,F0,AL)*(d*PI)*Li; }\n"
"    for(int q=0;q<uNPL;q++){ vec3 D=uPLp[q].xyz+rsph()*0.08-P; float dd=length(D); if(dd>=uPLp[q].w||dd<1e-4) continue; vec3 ld=D/dd; float nd=dot(N,ld); if(nd<=0.0) continue;\n"
"      if(uShadows==1 && trace(O,ld,length(P+D-O),true)) continue; float at=1.0-dd/uPLp[q].w; at*=at*uPLc[q].w; vec3 Li=uPLc[q].rgb*at;\n"
"      Dd+=base*(vec3(1.0)-Fv)*nd*Li; if(hasS) Dd+=specBRDF(N,V,ld,F0,AL)*(nd*PI)*Li*0.6; }\n"
"    if(b==0) L0+=thr*(Dd+E); else L1+=thr*(Dd+E);\n"
"    float pS=hasS?clamp(dot(Fv,vec3(0.3333))*2.0+0.1,0.1,0.6):0.0; bool ok=true;\n"
"    if(rnd()<pS){ vec3 Tt,Bt; onb(N,Tt,Bt); vec2 u=rnd2(); float a2=AL*AL, ct=sqrt((1.0-u.x)/(1.0+(a2-1.0)*u.x)), st2=sqrt(max(0.0,1.0-ct*ct)), ph=6.2831853*u.y;\n"
"      vec3 H=normalize(Tt*(st2*cos(ph))+Bt*(st2*sin(ph))+N*ct); vec3 l2=reflect(rd,H); float nl=dot(N,l2), vh=max(dot(V,H),1e-4);\n"
"      if(nl<=0.0) ok=false; else { thr*=fres(F0,vh)*(smithG(nl,nv,AL)*vh/(max(ct,1e-3)*nv*pS)); rd=l2; } }\n"
"    else { vec3 nd=N+((b==0)?sph(fract(oB+r2(uSeed))):rsph()); rd=dot(nd,nd)>1e-8?normalize(nd):N; thr*=base*(vec3(1.0)-Fv)/(1.0-pS); if(dot(rd,ng)<0.0) rd=reflect(rd,ng); }\n"
"    if(!ok) break; ro=O;\n"
"    if(b>=2){ float pr=clamp(max(thr.r,max(thr.g,thr.b)),0.08,0.95); if(rnd()>pr) break; thr/=pr; } }\n"
"  vec3 L=min(L0+min(L1,vec3(3.0)),vec3(6.0)); o=vec4(L*alpha,alpha); oN=vec4(gN*alpha,depth*alpha); oA=vec4(gA*alpha,alpha); }\n";
/* Khử nhiễu: tách màu bề mặt ra (giữ nét texture), lọc a-trous phần ánh sáng theo pháp tuyến/độ sâu/độ sáng, rồi nhân lại.
 * uMode 0 = chuẩn bị, 1 = một lượt lọc, 2 = ghép màu + sương mù. */
static const char *FS_DN = GLSL_HEAD
"out vec4 o; uniform sampler2D uAcc,uG,uAlb,uIn; uniform int uMode,uStep,uFog,uTone; uniform float uN,uSig,uFogS,uFogW;\n"
"vec3 alb(ivec2 p){ vec4 a=texelFetch(uAlb,p,0); return a.a>0.0?max(a.rgb/a.a,vec3(0.02)):vec3(1); }\n"
"float lum(vec3 c){ return dot(c,vec3(0.2126,0.7152,0.0722)); }\n"
"void main(){ ivec2 p=ivec2(gl_FragCoord.xy), sz=textureSize(uAcc,0);\n"
"  if(uMode==0){ vec4 s=texelFetch(uAcc,p,0); o=vec4(s.a>0.0?s.rgb/s.a/alb(p):vec3(0), s.a/uN); return; }\n"
"  vec4 c=texelFetch(uIn,p,0), g=texelFetch(uG,p,0); float hit=texelFetch(uAcc,p,0).a; vec3 n=hit>0.0?g.xyz/hit:vec3(0); float z=hit>0.0?g.w/hit:0.0;\n"
"  if(uMode==2){ vec3 L=c.rgb*alb(p); if(uFog==1&&hit>0.0){ float f=(z-uFogS)/uFogW; if(f>0.0){ f=min(f,1.0)*0.9; vec3 fc=vec3(71,84,107)/255.0; L=mix(L,fc*fc,f); } }\n"
"    if(uTone==1){ vec3 x=L*1.15; L=(x*(2.51*x+0.03))/(x*(2.43*x+0.59)+0.14); }   /* ACES filmic như Unity */\n"
"    o=vec4(sqrt(clamp(L,0.0,1.0))*c.a,c.a); return; }\n"
"  if(hit<=0.0){ o=c; return; }\n"
"  const float K[3]=float[3](0.375,0.25,0.0625); vec3 sum=vec3(0); float ws=0.0, l0=lum(c.rgb);\n"
"  for(int j=-2;j<=2;j++) for(int i=-2;i<=2;i++){ ivec2 q=p+ivec2(i,j)*uStep; if(q.x<0||q.y<0||q.x>=sz.x||q.y>=sz.y) continue;\n"
"    float h2=texelFetch(uAcc,q,0).a; if(h2<=0.0) continue; vec4 g2=texelFetch(uG,q,0); vec3 v=texelFetch(uIn,q,0).rgb;\n"
"    float w=K[abs(i)]*K[abs(j)]*pow(max(dot(n,g2.xyz/h2),0.0),64.0)*exp(-abs(z-g2.w/h2)/(0.01*z*float(uStep)+1e-4))*exp(-abs(l0-lum(v))/(uSig*(l0+0.2)));\n"
"    sum+=v*w; ws+=w; }\n"
"  o=vec4(ws>0.0?sum/ws:c.rgb, c.a); }\n";

static GLu sh_build(GLe type, const char *src) {
    GLu s = glCreateShader(type); glShaderSource(s, 1, &src, NULL); glCompileShader(s); GLi ok = 0; glGetShaderiv(s, 0x8B81, &ok);
    if (!ok) { char log[1024] = ""; glGetShaderInfoLog(s, sizeof log, NULL, log); fprintf(stderr, "shader: %s\n", log); glDeleteShader(s); return 0; }
    return s;
}
static GLu prog_build(const char *vs, const char *fs) {
    GLu v = sh_build(0x8B31, vs), f = sh_build(0x8B30, fs); if (!v || !f) return 0;
    GLu p = glCreateProgram(); glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p); glDeleteShader(v); glDeleteShader(f);
    GLi ok = 0; glGetProgramiv(p, 0x8B82, &ok); if (!ok) { char log[1024] = ""; glGetProgramInfoLog(p, sizeof log, NULL, log); fprintf(stderr, "link: %s\n", log); return 0; }
    return p;
}
#define UL(p, n) glGetUniformLocation(p, n)

static int gpu_init(void) {
    if (G.state) return G.state > 0;
    if (!ctx_create()) return 0;
#define GLF(ret, name, args) *(void **)&gl##name = gpu_getproc("gl" #name); if (!gl##name) return gpu_fail("thieu ham gl" #name);
    GL_LIST
#undef GLF
    snprintf(G.name, sizeof G.name, "%s", (const char *)glGetString(0x1F01));
    G.soft = (strstr(G.name, "llvmpipe") || strstr(G.name, "softpipe") || strstr(G.name, "SwiftShader")) && !getenv("GK_ALLOWSOFT");
    G.prog = prog_build(VS_SCENE, FS_SCENE); G.sprog = prog_build(VS_SHADOW, FS_SHADOW);
    if (!G.prog || !G.sprog) return gpu_fail("khong bien dich duoc shader");
    G.ptprog = prog_build(VS_FULL, FS_PT); G.dnprog = prog_build(VS_FULL, FS_DN);   /* hỏng thì chỉ mất path tracing */
    GLi s = 1, si = 1; glGetIntegerv(0x8D57, &s); glGetIntegerv(0x9110, &si); G.samples = s < si ? s : si; if (G.samples > 4) G.samples = 4; if (G.samples < 2) G.samples = 0;
    glGetIntegerv(0x8C2B, &G.max_tbo); glGetIntegerv(0x88FF, &G.max_layers);
    glGenVertexArrays(1, &G.vao0);
    glGenTextures(1, &G.stex); glBindTexture(0x0DE1, G.stex); glTexImage2D(0x0DE1, 0, 0x81A6, GSMS, GSMS, 0, 0x1902, 0x1406, NULL);
    glTexParameteri(0x0DE1, 0x2801, 0x2600); glTexParameteri(0x0DE1, 0x2800, 0x2600);
    glGenFramebuffers(1, &G.sfbo); glBindFramebuffer(0x8D40, G.sfbo); glFramebufferTexture2D(0x8D40, 0x8D00, 0x0DE1, G.stex, 0);
    { GLe none = 0; glDrawBuffers(1, &none); glReadBuffer(0); }
    if (glCheckFramebufferStatus(0x8D40) != 0x8CD5) return gpu_fail("FBO bong do loi");
    G.pprog = prog_build(VS_POINT, FS_POINT);
    glGenTextures(1, &G.ptex); glBindTexture(0x0DE1, G.ptex); glTexImage2D(0x0DE1, 0, 0x81A6, 6 * PSZ, NPS * PSZ, 0, 0x1902, 0x1406, NULL);
    glTexParameteri(0x0DE1, 0x2801, 0x2600); glTexParameteri(0x0DE1, 0x2800, 0x2600);
    glGenFramebuffers(1, &G.pfbo); glBindFramebuffer(0x8D40, G.pfbo); glFramebufferTexture2D(0x8D40, 0x8D00, 0x0DE1, G.ptex, 0);
    { GLe none = 0; glDrawBuffers(1, &none); glReadBuffer(0); }
    if (!G.pprog || glCheckFramebufferStatus(0x8D40) != 0x8CD5) G.pprog = 0;   /* hỏng thì chỉ mất bóng đèn điểm */
    G.mgen = mesh_gen; G.state = 1; fprintf(stderr, "GPU: %s (MSAA %d)\n", G.name, G.samples); return 1;
}

static GLu rb_make(GLe fmt, int samples, int w, int h) { GLu r; glGenRenderbuffers(1, &r); glBindRenderbuffer(0x8D41, r); glRenderbufferStorageMultisample(0x8D41, samples, fmt, w, h); return r; }
static int fbo_size(int w, int h) {
    if (G.fbo && G.fw == w && G.fh == h) return 1;
    if (G.fbo) { GLu f[2] = {G.fbo, G.rfbo}, r[5] = {G.rb_col, G.rb_id, G.rb_dep, G.rcol, G.rid}; glDeleteFramebuffers(2, f); glDeleteRenderbuffers(5, r); }
    static const GLe two[2] = {0x8CE0, 0x8CE1};
    G.rb_col = rb_make(0x8058, G.samples, w, h); G.rb_id = rb_make(0x8235, G.samples, w, h); G.rb_dep = rb_make(0x81A6, G.samples, w, h);
    glGenFramebuffers(1, &G.fbo); glBindFramebuffer(0x8D40, G.fbo);
    glFramebufferRenderbuffer(0x8D40, 0x8CE0, 0x8D41, G.rb_col); glFramebufferRenderbuffer(0x8D40, 0x8CE1, 0x8D41, G.rb_id); glFramebufferRenderbuffer(0x8D40, 0x8D00, 0x8D41, G.rb_dep);
    glDrawBuffers(2, two); if (glCheckFramebufferStatus(0x8D40) != 0x8CD5) return 0;
    G.rcol = rb_make(0x8058, 0, w, h); G.rid = rb_make(0x8235, 0, w, h);
    glGenFramebuffers(1, &G.rfbo); glBindFramebuffer(0x8D40, G.rfbo);
    glFramebufferRenderbuffer(0x8D40, 0x8CE0, 0x8D41, G.rcol); glFramebufferRenderbuffer(0x8D40, 0x8CE1, 0x8D41, G.rid);
    if (glCheckFramebufferStatus(0x8D40) != 0x8CD5) return 0;
    G.fw = w; G.fh = h; return 1;
}

/* ---------------- mesh và texture trên GPU ---------------- */
static void tri_normals(int mh, int t, float n[3][3]) {   /* pháp tuyến cục bộ; 0 = phẳng (tính trong shader) */
    int cust = mh >= MESH0 && MCn[mh], smooth = cust || mh == SH_SPHERE || (mh == SH_CYL && (t & 3) < 2);
    for (int k = 0; k < 3; k++) {
        if (cust) memcpy(n[k], &MCn[mh][9 * t + 3 * k], 12);
        else if (smooth) { const float *v = VTX(mh, t, k); n[k][0] = v[0] * 2; n[k][1] = mh == SH_CYL ? 0 : v[1] * 2; n[k][2] = v[2] * 2; }
        else n[k][0] = n[k][1] = n[k][2] = 0;
    }
}
static int tri_slot(int mh, int t) { int ns = MNS[mh]; if (ns <= 0) return 0; int s = MTs[mh] ? MTs[mh][t] : 0; return s >= ns ? ns - 1 : s; }
static void mesh_gpu_free(void) {
    for (int m = 0; m < NMESHES; m++) if (G.m[m].vao) { glDeleteVertexArrays(1, &G.m[m].vao); glDeleteBuffers(1, &G.m[m].vbo); G.m[m].vao = G.m[m].vbo = 0; }
    for (int i = 0; i < MAXTEX; i++) if (G.tex[i]) { glDeleteTextures(1, &G.tex[i]); G.tex[i] = 0; G.texsrc[i] = NULL; }
}
static int mesh_gpu(int mh) {
    if (G.m[mh].vao) return 1;
    int nt = MNT[mh]; if (nt < 1) return 0;
    float *buf = malloc((size_t)nt * 24 * sizeof(float)); if (!buf) return 0;
    int ns = MNS[mh] > 0 ? MNS[mh] : 1, cnt[MAXSLOT] = {0}, pos[MAXSLOT];
    for (int t = 0; t < nt; t++) cnt[tri_slot(mh, t)]++;
    for (int s = 0, a = 0; s < ns; s++) { pos[s] = a; G.m[mh].first[s] = a * 3; G.m[mh].count[s] = cnt[s] * 3; a += cnt[s]; }
    for (int t = 0; t < nt; t++) {
        float *o = buf + 24 * (size_t)pos[tri_slot(mh, t)]++, n[3][3]; tri_normals(mh, t, n);
        for (int k = 0; k < 3; k++, o += 8) { memcpy(o, VTX(mh, t, k), 12); memcpy(o + 3, n[k], 12); if (MUV[mh]) memcpy(o + 6, &MUV[mh][6 * t + 2 * k], 8); else o[6] = o[7] = 0; }
    }
    G.m[mh].ns = ns;
    glGenVertexArrays(1, &G.m[mh].vao); glBindVertexArray(G.m[mh].vao); glGenBuffers(1, &G.m[mh].vbo); glBindBuffer(0x8892, G.m[mh].vbo);
    glBufferData(0x8892, (ptrdiff_t)nt * 24 * (ptrdiff_t)sizeof(float), buf, 0x88E4);
    for (int a = 0; a < 3; a++) { glEnableVertexAttribArray(a); glVertexAttribPointer(a, a == 2 ? 2 : 3, 0x1406, 0, 32, (const void *)(size_t)(a * 12)); }
    free(buf); return 1;
}
static void tex_gpu(int i) {   /* tải mipmap đã dựng sẵn lên GPU (một lần) rồi bind */
    const Tex *t = &TX[i];
    if (G.tex[i] && G.texsrc[i] == t->mip[0]) { glBindTexture(0x0DE1, G.tex[i]); return; }
    if (!G.tex[i]) glGenTextures(1, &G.tex[i]);
    glBindTexture(0x0DE1, G.tex[i]);
    for (int l = 0; l < t->nm; l++) glTexImage2D(0x0DE1, l, 0x8058, t->mw[l], t->mh[l], 0, 0x80E1, 0x1401, t->mip[l]);
    glTexParameteri(0x0DE1, 0x813D, t->nm - 1); glTexParameteri(0x0DE1, 0x2801, t->nm > 1 ? 0x2703 : 0x2601); glTexParameteri(0x0DE1, 0x2800, 0x2601);
    G.texsrc[i] = t->mip[0];
}
static int slot_nrm(int mh, int s) { if (MNS[mh] <= 0 || !MUV[mh]) return -1; int t = MSL[mh][s].nrm - 1; return t >= 0 && t < ntex && TX[t].nm > 0 ? t : -1; }
static int slot_tex(int mh, int s) { if (MNS[mh] <= 0 || !MUV[mh]) return -1; int t = MSL[mh][s].tex; return t >= 0 && t < ntex && TX[t].nm > 0 ? t : -1; }

/* ---------------- BVH cho path tracing ---------------- */
typedef struct { float mn[3], first, mx[3], count; } BNode;
typedef struct { float mn[3], mx[3], c[3]; } BRef;
static void box_add(float *mn, float *mx, const float *a, const float *b) { for (int j = 0; j < 3; j++) { if (a[j] < mn[j]) mn[j] = a[j]; if (b[j] > mx[j]) mx[j] = b[j]; } }
static float box_area(const float *mn, const float *mx) { float x = mx[0] - mn[0], y = mx[1] - mn[1], z = mx[2] - mn[2]; return x < 0 ? 0 : x * y + y * z + z * x; }
static int bvh_axis; static const BRef *bvh_ref;
static int bvh_cmp(const void *a, const void *b) { float x = bvh_ref[*(const int *)a].c[bvh_axis], y = bvh_ref[*(const int *)b].c[bvh_axis]; return x < y ? -1 : x > y; }
static void bvh_build(BNode *nd, int *nn, int node, int *idx, int first, int count, int depth) {
    BNode *N = &nd[node]; float cmn[3] = {1e30f, 1e30f, 1e30f}, cmx[3] = {-1e30f, -1e30f, -1e30f};
    for (int j = 0; j < 3; j++) { N->mn[j] = 1e30f; N->mx[j] = -1e30f; }
    for (int i = first; i < first + count; i++) { const BRef *r = &bvh_ref[idx[i]]; box_add(N->mn, N->mx, r->mn, r->mx); box_add(cmn, cmx, r->c, r->c); }
    int ax = 0; for (int j = 1; j < 3; j++) if (cmx[j] - cmn[j] > cmx[ax] - cmn[ax]) ax = j;
    if (count <= 4 || depth >= 38) { N->first = (float)first; N->count = (float)count; return; }
    int mid = first; float ext = cmx[ax] - cmn[ax];
    if (depth < 20 && ext > 1e-9f) {   /* SAH chia 12 ngăn */
        enum { NB = 12 }; float bmn[NB][3], bmx[NB][3], k = NB * 0.9999f / ext; int bc[NB] = {0};
        for (int b = 0; b < NB; b++) for (int j = 0; j < 3; j++) { bmn[b][j] = 1e30f; bmx[b][j] = -1e30f; }
        for (int i = first; i < first + count; i++) { const BRef *r = &bvh_ref[idx[i]]; int b = (int)((r->c[ax] - cmn[ax]) * k); bc[b]++; box_add(bmn[b], bmx[b], r->mn, r->mx); }
        float rarea[NB], mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f}; int rcnt[NB], c = 0;
        for (int b = NB - 1; b > 0; b--) { box_add(mn, mx, bmn[b], bmx[b]); c += bc[b]; rarea[b] = box_area(mn, mx); rcnt[b] = c; }
        for (int j = 0; j < 3; j++) { mn[j] = 1e30f; mx[j] = -1e30f; }
        float best = 1e30f; int split = -1; c = 0;
        for (int b = 0; b < NB - 1; b++) { box_add(mn, mx, bmn[b], bmx[b]); c += bc[b]; if (!c || !rcnt[b + 1]) continue; float cost = box_area(mn, mx) * c + rarea[b + 1] * rcnt[b + 1]; if (cost < best) { best = cost; split = b; } }
        if (split >= 0) for (int i = first; i < first + count; i++) if ((int)((bvh_ref[idx[i]].c[ax] - cmn[ax]) * k) <= split) { int t = idx[i]; idx[i] = idx[mid]; idx[mid++] = t; }
    }
    if (mid == first || mid == first + count) { bvh_axis = ax; qsort(idx + first, (size_t)count, sizeof *idx, bvh_cmp); mid = first + count / 2; }
    int kid = *nn; *nn += 2; N->first = (float)kid; N->count = 0;
    bvh_build(nd, nn, kid, idx, first, mid - first, depth + 1); bvh_build(nd, nn, kid + 1, idx, mid, first + count - mid, depth + 1);
}
static void pt_textures(void) {
    unsigned long long h = 1469598103934665603ull; h = fnv_mix(h, &mesh_gen, sizeof mesh_gen); h = fnv_mix(h, &ntex, sizeof ntex);
    if (G.arr && h == G.arr_sig) return;
    if (!G.arr) glGenTextures(1, &G.arr);
    glBindTexture(0x8C1A, G.arr);
    int n = ntex < 1 ? 1 : ntex > G.max_layers ? G.max_layers : ntex, S_ = ntex ? PT_TEXS : 1;
    glTexImage3D(0x8C1A, 0, 0x8058, S_, S_, n, 0, 0x80E1, 0x1401, NULL);
    u32 *p = malloc((size_t)S_ * S_ * 4); if (!p) return;
    for (int i = 0; i < n && i < ntex; i++) {
        const Tex *t = &TX[i]; int lv = 0; while (lv + 1 < t->nm && t->mw[lv + 1] >= S_) lv++;
        for (int y = 0; y < S_; y++) for (int x = 0; x < S_; x++) { float c[4]; tex_sample(t, (x + .5f) / S_, 1 - (y + .5f) / S_, lv, c);
            p[(size_t)y * S_ + x] = (u32)(c[3] * 255 + .5f) << 24 | (u32)(c[0] * 255 + .5f) << 16 | (u32)(c[1] * 255 + .5f) << 8 | (u32)(c[2] * 255 + .5f); }
        glTexSubImage3D(0x8C1A, 0, 0, 0, i, S_, S_, 1, 0x80E1, 0x1401, p);
    }
    free(p); glTexParameteri(0x8C1A, 0x2801, 0x2601); glTexParameteri(0x8C1A, 0x2800, 0x2601); G.arr_sig = h;
}
static unsigned long long pt_geo_sig(void) {
    unsigned long long h = 1469598103934665603ull; h = fnv_mix(h, &mesh_gen, sizeof mesh_gen);
    for (int i = 0; i < sc.n; i++) { const Obj *o = &sc.o[i]; if (!vis[i] || o->shape == SH_EMPTY) continue; int mh = mesh_of(o);
        h = fnv_mix(h, wm[i].m, sizeof wm[i].m); h = fnv_mix(h, &mh, sizeof mh); h = fnv_mix(h, &o->col, 4); h = fnv_mix(h, &o->spec, 4); h = fnv_mix(h, &o->emit, 4); h = fnv_mix(h, &o->shape, sizeof o->shape); }
    return h;
}
static struct { pthread_t th; int run; int done; float *raw, *out; BRef *ref; int *idx; BNode *nd; size_t n; int nn; unsigned long long sig; } PB;
static void *pb_main(void *a) {
    (void)a; PB.nn = 1; bvh_ref = PB.ref; bvh_build(PB.nd, &PB.nn, 0, PB.idx, 0, (int)PB.n, 0);
    for (size_t i = 0; i < PB.n; i++) memcpy(PB.out + 32 * i, PB.raw + 32 * (size_t)PB.idx[i], 32 * sizeof *PB.out);
    __atomic_store_n(&PB.done, 1, __ATOMIC_RELEASE); return NULL;
}
static void pb_upload(void) {
    glBindBuffer(0x8C2A, G.tbuf[0]); glBufferData(0x8C2A, (ptrdiff_t)(PB.n * 32 * sizeof *PB.out), PB.out, 0x88E4);
    glBindBuffer(0x8C2A, G.tbuf[1]); glBufferData(0x8C2A, (ptrdiff_t)((size_t)PB.nn * sizeof *PB.nd), PB.nd, 0x88E4);
    for (int i = 0; i < 2; i++) { glBindTexture(0x8C2A, G.ttex[i]); glTexBuffer(0x8C2A, 0x8814, G.tbuf[i]); }
    free(PB.raw); free(PB.out); free(PB.ref); free(PB.idx); free(PB.nd); G.ntri = (int)PB.n; G.geo_sig = PB.sig;
}
static int pt_geometry(void) {   /* 1 = sẵn sàng, 0 = lỗi / trống, 2 = đang dựng BVH ở luồng nền (tạm dùng raster) */   /* gom tam giác toàn cảnh (toạ độ thế giới), dựng BVH, nạp vào texture buffer */
    unsigned long long sig = pt_geo_sig();
    if (PB.run) {   /* BVH đang dựng ở luồng nền */
        if (!__atomic_load_n(&PB.done, __ATOMIC_ACQUIRE)) return 2;
        pthread_join(PB.th, NULL); PB.run = 0;
        if (PB.sig == sig) { pb_upload(); return 1; }
        free(PB.raw); free(PB.out); free(PB.ref); free(PB.idx); free(PB.nd);   /* cảnh đã đổi tiếp: bỏ bản này, dựng bản mới */
    }
    if (G.tbuf[0] && sig == G.geo_sig) return G.ntri > 0;
    if (!G.tbuf[0]) { glGenBuffers(2, G.tbuf); glGenTextures(2, G.ttex); }
    G.geo_sig = sig; G.ntri = 0;
    size_t n = 0; for (int i = 0; i < sc.n; i++) if (vis[i] && sc.o[i].shape != SH_EMPTY) n += MNT[mesh_of(&sc.o[i])];
    if (!n || n * 8 > (size_t)G.max_tbo || n > 4000000) { if (n) set_msg("PATH TRACE: TOO MANY TRIANGLES"); return 0; }
    float *raw = malloc(n * 32 * sizeof *raw), *out = malloc(n * 32 * sizeof *out); BRef *ref = malloc(n * sizeof *ref);
    int *idx = malloc(n * sizeof *idx); BNode *nd = malloc((2 * n + 1) * sizeof *nd);
    if (!raw || !out || !ref || !idx || !nd) { free(raw); free(out); free(ref); free(idx); free(nd); return 0; }
    size_t k = 0;
    for (int i = 0; i < sc.n; i++) {
        const Obj *o = &sc.o[i]; if (!vis[i] || o->shape == SH_EMPTY) continue; int mh = mesh_of(o); const float *m = wm[i].m;
        float lr = lin2(o->col >> 16 & 255), lg = lin2(o->col >> 8 & 255), lb = lin2(o->col & 255);
        for (int t = 0; t < MNT[mh]; t++, k++) {
            float *q = raw + 32 * k, ln[3][3], w[3][3], uv[6] = {0}; tri_normals(mh, t, ln); if (MUV[mh]) memcpy(uv, &MUV[mh][6 * t], sizeof uv);
            BRef *r = &ref[k]; for (int j = 0; j < 3; j++) { r->mn[j] = 1e30f; r->mx[j] = -1e30f; }
            for (int v = 0; v < 3; v++) {
                m4_pt(&wm[i], VTX(mh, t, v), w[v]); box_add(r->mn, r->mx, w[v], w[v]); memcpy(q + 4 * v, w[v], 12);
                float *N = q + 12 + 4 * v; for (int j = 0; j < 3; j++) N[j] = m[4 * j] * ln[v][0] + m[4 * j + 1] * ln[v][1] + m[4 * j + 2] * ln[v][2];
                float l = sqrtf(N[0] * N[0] + N[1] * N[1] + N[2] * N[2]); if (l > 1e-9f) { N[0] /= l; N[1] /= l; N[2] /= l; }
            }
            q[3] = uv[0]; q[7] = uv[1]; q[11] = uv[2]; q[15] = uv[3]; q[19] = uv[4]; q[23] = uv[5];
            float c[3] = {lr, lg, lb}; int tex = -1, cut = 0, nrm = -1;
            if (MNS[mh] > 0) { int s = tri_slot(mh, t); u32 sc_ = MSL[mh][s].col; c[0] *= lin2(sc_ >> 16 & 255); c[1] *= lin2(sc_ >> 8 & 255); c[2] *= lin2(sc_ & 255); tex = slot_tex(mh, s); nrm = slot_nrm(mh, s); if (nrm >= G.max_layers) nrm = -1; if (tex >= G.max_layers) tex = -1; if (tex >= 0) cut = TX[tex].cut; }
            memcpy(q + 24, c, 12); q[27] = (float)tex; q[28] = o->spec; q[29] = o->emit; q[30] = (float)((o->shape == SH_PLANE) | cut << 1); q[31] = (float)nrm;
            for (int j = 0; j < 3; j++) r->c[j] = (r->mn[j] + r->mx[j]) * .5f;
            idx[k] = (int)k;
        }
    }
    PB.raw = raw; PB.out = out; PB.ref = ref; PB.idx = idx; PB.nd = nd; PB.n = n; PB.sig = sig; PB.done = 0; PB.run = 1;
    if (ov_on && pthread_create(&PB.th, NULL, pb_main, NULL) == 0) return 2;   /* cửa sổ: dựng nền, không giật khi kéo vật thể */
    pb_main(NULL); PB.run = 0; pb_upload(); return 1;   /* xuất ảnh/video hoặc không tạo được luồng: dựng ngay */
}
static void tex_target(GLu t, GLe fmt, GLe type, int w, int h) {
    glBindTexture(0x0DE1, t); glTexImage2D(0x0DE1, 0, fmt, w, h, 0, 0x1908, type, NULL); glTexParameteri(0x0DE1, 0x2801, 0x2600); glTexParameteri(0x0DE1, 0x2800, 0x2600);
}
static int acc_size(int w, int h) {
    if (G.acc_fbo && G.aw == w && G.ah == h) return 1;
    if (!G.acc_fbo) { glGenFramebuffers(1, &G.acc_fbo); glGenFramebuffers(1, &G.out_fbo); glGenFramebuffers(2, G.dn_fbo);
        glGenTextures(1, &G.acc_tex); glGenTextures(1, &G.gn_tex); glGenTextures(1, &G.alb_tex); glGenTextures(1, &G.out_tex); glGenTextures(2, G.dn_tex); }
    glActiveTexture(0x84C0);
    tex_target(G.acc_tex, 0x8814, 0x1406, w, h); tex_target(G.gn_tex, 0x8814, 0x1406, w, h); tex_target(G.alb_tex, 0x8814, 0x1406, w, h);
    tex_target(G.out_tex, 0x8058, 0x1401, w, h); tex_target(G.dn_tex[0], 0x881A, 0x1406, w, h); tex_target(G.dn_tex[1], 0x881A, 0x1406, w, h);
    static const GLe three[3] = {0x8CE0, 0x8CE1, 0x8CE2};
    glBindFramebuffer(0x8D40, G.acc_fbo); glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, G.acc_tex, 0); glFramebufferTexture2D(0x8D40, 0x8CE1, 0x0DE1, G.gn_tex, 0); glFramebufferTexture2D(0x8D40, 0x8CE2, 0x0DE1, G.alb_tex, 0);
    glDrawBuffers(3, three); if (glCheckFramebufferStatus(0x8D40) != 0x8CD5) return 0;
    for (int i = 0; i < 2; i++) { glBindFramebuffer(0x8D40, G.dn_fbo[i]); glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, G.dn_tex[i], 0); if (glCheckFramebufferStatus(0x8D40) != 0x8CD5) return 0; }
    glBindFramebuffer(0x8D40, G.out_fbo); glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, G.out_tex, 0);
    G.aw = w; G.ah = h; G.view_sig = 0; return 1;
}
static void acc_clear(void) { float z[4] = {0}; for (int i = 0; i < 3; i++) glClearBufferfv(0x1800, i, z); }
static void pt_resolve(void) {   /* acc -> out_fbo, có hoặc không khử nhiễu */
    GLu p = G.dnprog; glUseProgram(p); glDisable(0x0BE2);
    glActiveTexture(0x84C0); glBindTexture(0x0DE1, G.acc_tex); glActiveTexture(0x84C1); glBindTexture(0x0DE1, G.gn_tex); glActiveTexture(0x84C2); glBindTexture(0x0DE1, G.alb_tex);
    glUniform1i(UL(p, "uAcc"), 0); glUniform1i(UL(p, "uG"), 1); glUniform1i(UL(p, "uAlb"), 2); glUniform1i(UL(p, "uIn"), 3);
    glUniform1f(UL(p, "uN"), (float)g_pt_n); glUniform1f(UL(p, "uSig"), 2.f / sqrtf((float)g_pt_n) + 0.02f);   /* càng nhiều mẫu lọc càng nhẹ */
    glUniform1i(UL(p, "uFog"), lt.fog); glUniform1f(UL(p, "uFogS"), fog_s); glUniform1f(UL(p, "uFogW"), fog_w);
    { static int tm = -1; if (tm < 0) { const char *e = getenv("GK_TONEMAP"); tm = !(e && atoi(e) == 0); } glUniform1i(UL(p, "uTone"), tm); }
    GLi mode = UL(p, "uMode"), step = UL(p, "uStep"); int cur = 0, passes = !g_denoise ? 0 : !ov_on || g_pt_n < 4 ? 4 : g_pt_n < 32 ? 3 : g_pt_n < 128 ? 2 : 1;   /* nhiều mẫu thì ít lượt lọc: nhẹ máy hơn */
    glUniform1i(mode, 0); glActiveTexture(0x84C3); glBindTexture(0x0DE1, 0); glBindFramebuffer(0x8D40, G.dn_fbo[0]); glDrawArrays(4, 0, 3);
    for (int i = 0; i < passes; i++, cur ^= 1) { glBindTexture(0x0DE1, G.dn_tex[cur]); glBindFramebuffer(0x8D40, G.dn_fbo[cur ^ 1]); glUniform1i(mode, 1); glUniform1i(step, 1 << i); glDrawArrays(4, 0, 3); }
    glBindTexture(0x0DE1, G.dn_tex[cur]); glBindFramebuffer(0x8D40, G.out_fbo); glUniform1i(mode, 2); glDrawArrays(4, 0, 3);
    glBindTexture(0x0DE1, 0); glActiveTexture(0x84C0);
}

/* ---------------- vẽ ---------------- */
static struct { int x0, y0, w; } CPJ;
static void composite_rows(int ya, int yb, void *c) {
    (void)c; const int x0 = CPJ.x0, y0 = CPJ.y0, w = CPJ.w;
    for (int y = ya; y < yb; y++) {
        u32 *d = fb + (size_t)(y0 + y) * W + x0; const u32 *s = G.pix + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            u32 c = s[x], a = c >> 24; if (a == 255) d[x] = c; else if (a || (c & 0xffffffu)) {
                u32 b = d[x], ia = 255 - a, o = 0xff000000u;
                for (int sh = 0; sh <= 16; sh += 8) { u32 v = (c >> sh & 255) + ((b >> sh & 255) * ia + 127) / 255; o |= (v > 255 ? 255 : v) << sh; }
                d[x] = o;
            }
        }
    }
}
static void composite(int x0, int y0, int w, int h) {   /* G.pix (màu nhân sẵn alpha) đè lên nền trời + lưới đã vẽ trong fb (chạy song song theo dải hàng) */
    CPJ.x0 = x0; CPJ.y0 = y0; CPJ.w = w; par_rows(0, h, composite_rows, NULL);
}
static void set_cam(GLu p, int x0, int y0, int w, int h) {
    glUniform3f(UL(p, "uEye"), cam.ex, cam.ey, cam.ez); glUniform3f(UL(p, "uR"), cam.rx, cam.ry, cam.rz);
    glUniform3f(UL(p, "uU"), cam.ux, cam.uy, cam.uz); glUniform3f(UL(p, "uF"), cam.fx, cam.fy, cam.fz);
    glUniform4f(UL(p, "uProj"), 2 * cam.fpx / w, 2 * cam.fpx / h, 2.f * (cam.cx - x0) / w - 1 + fx_jx, 2.f * (cam.cy - y0) / h - 1 + fx_jy);
}
static void set_lights(GLu p) {
    float pp[32], pc[32];
    for (int q = 0; q < npl; q++) { memcpy(pp + 4 * q, PL[q].p, 12); pp[4 * q + 3] = PL[q].rg; memcpy(pc + 4 * q, PL[q].c, 12); pc[4 * q + 3] = PL[q].in; }
    if (npl) { glUniform4fv(UL(p, "uPLp"), npl, pp); glUniform4fv(UL(p, "uPLc"), npl, pc); }
    glUniform1i(UL(p, "uNPL"), npl); glUniform3f(UL(p, "uLd"), Ld[0], Ld[1], Ld[2]);
    glUniform1f(UL(p, "uInten"), lt.inten); glUniform1f(UL(p, "uAmb"), lt.amb); glUniform1f(UL(p, "uFogS"), fog_s); glUniform1f(UL(p, "uFogW"), fog_w);
    glUniform1i(UL(p, "uSpecOn"), lt.spec); glUniform1i(UL(p, "uFog"), lt.fog);
}
static void point_shadows(void) {   /* cube map (6 mặt trong một atlas) cho NPS đèn đầu tiên; chỉ dựng lại khi cảnh đổi */
    int n = npl < NPS ? npl : NPS; unsigned long long sig = pt_geo_sig();
    for (int q = 0; q < n; q++) { sig = fnv_mix(sig, PL[q].p, 12); sig = fnv_mix(sig, &PL[q].rg, 4); }
    sig = fnv_mix(sig, &n, sizeof n); if (sig == G.pl_sig) return; G.pl_sig = sig;
    static const float F[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}, R_[6][3] = {{0,0,1},{0,0,1},{1,0,0},{1,0,0},{1,0,0},{1,0,0}}, U_[6][3] = {{0,1,0},{0,1,0},{0,0,1},{0,0,1},{0,1,0},{0,1,0}};
    GLu p = G.pprog; glUseProgram(p); glBindFramebuffer(0x8D40, G.pfbo); glEnable(0x0B71); glDepthFunc(0x0201);
    glViewport(0, 0, 6 * PSZ, NPS * PSZ); { float one = 1; glClearBufferfv(0x1801, 0, &one); }
    GLi um = UL(p, "uM");
    for (int q = 0; q < n; q++) {
        glUniform3f(UL(p, "uL"), PL[q].p[0], PL[q].p[1], PL[q].p[2]); glUniform1f(UL(p, "uRange"), PL[q].rg);
        for (int f = 0; f < 6; f++) {
            glViewport(f * PSZ, q * PSZ, PSZ, PSZ);
            glUniform3fv(UL(p, "uF"), 1, F[f]); glUniform3fv(UL(p, "uR"), 1, R_[f]); glUniform3fv(UL(p, "uU"), 1, U_[f]);
            for (int i = 0; i < sc.n; i++) { Obj *o = &sc.o[i]; if (!vis[i] || o->shape == SH_EMPTY) continue; int mh = mesh_of(o); if (!MNT[mh] || !mesh_gpu(mh)) continue;
                glUniformMatrix4fv(um, 1, 1, wm[i].m); glBindVertexArray(G.m[mh].vao); glDrawArrays(4, 0, MNT[mh] * 3); }
        }
    }
}
typedef struct { float c[3], R, rt[3], up[3], k; int st, on; } SMap;
static SMap sm_pass(void) {   /* bản đồ bóng của mặt trời (GSMS x GSMS), dùng chung cho raster thường và đường FX; cùng phép chiếu với bản CPU */
    SMap m = {{0}, 1, {1, 0, 0}, {0, 1, 0}, 1, 1, 0};
    if (!lt.shadows) return m;
    float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f}; int any = 0;
    for (int i = 0; i < sc.n; i++) { Obj *o = &sc.o[i]; if (!vis[i] || o->shape == SH_EMPTY || o->shape == SH_PLANE) continue; int mh = mesh_of(o); if (!MNT[mh]) continue;
        const float *b = mesh_bb(mh); for (int q = 0; q < 8; q++) { float p[3] = {q & 1 ? b[3] : b[0], q & 2 ? b[4] : b[1], q & 4 ? b[5] : b[2]}, v[3]; m4_pt(&wm[i], p, v); box_add(mn, mx, v, v); any = 1; } }
    if (!any) return m;
    for (int j = 0; j < 3; j++) m.c[j] = (mn[j] + mx[j]) / 2;
    float ex = mx[0] - mn[0], ey = mx[1] - mn[1], ez = mx[2] - mn[2]; m.R = sqrtf(ex * ex + ey * ey + ez * ez) / 2 + .05f;
    float ax = Ld[2], az = -Ld[0], al = sqrtf(ax * ax + az * az); if (al < 1e-4f) { ax = 1; az = 0; al = 1; } ax /= al; az /= al;
    m.rt[0] = ax; m.rt[2] = az; m.up[0] = Ld[1] * az; m.up[1] = Ld[2] * ax - Ld[0] * az; m.up[2] = -Ld[1] * ax;
    m.k = GSMS / (2 * m.R); m.st = (int)(0.03f * m.k + .5f); if (m.st < 1) m.st = 1; if (m.st > 6) m.st = 6;
    GLu p = G.sprog; glUseProgram(p); glBindFramebuffer(0x8D40, G.sfbo); glViewport(0, 0, GSMS, GSMS); glEnable(0x0B71); glDepthMask(1);
    float one = 1; glClearBufferfv(0x1801, 0, &one);
    glUniform3f(UL(p, "uSmC"), m.c[0], m.c[1], m.c[2]); glUniform3f(UL(p, "uSmRt"), m.rt[0], m.rt[1], m.rt[2]); glUniform3f(UL(p, "uSmUp"), m.up[0], m.up[1], m.up[2]);
    glUniform3f(UL(p, "uLd"), Ld[0], Ld[1], Ld[2]); glUniform1f(UL(p, "uSmK"), m.k); glUniform1f(UL(p, "uSmR"), m.R);
    GLi um = UL(p, "uM");
    for (int i = 0; i < sc.n; i++) { Obj *o = &sc.o[i]; if (!vis[i] || o->shape == SH_EMPTY || o->shape == SH_PLANE) continue; int mh = mesh_of(o); if (!mesh_gpu(mh)) continue;
        glUniformMatrix4fv(um, 1, 1, wm[i].m); glBindVertexArray(G.m[mh].vao); glDrawArrays(4, 0, MNT[mh] * 3); }
    m.on = 1; return m;
}
static void draw_objs(GLu p, int pre) {   /* vẽ cả cảnh bằng chương trình p; pre = 1: lượt vẽ trước (chỉ độ sâu + pháp tuyến), bỏ màu/id/normal map */
    GLi um = UL(p, "uM"), uc = UL(p, "uCol"), uid = UL(p, "uId"), upl = UL(p, "uPlane"), usp = UL(p, "uSpec"), uem = UL(p, "uEmit"), umt = UL(p, "uMetal"), uwt = UL(p, "uWater"), usw = UL(p, "uSway"), umd = UL(p, "uMode"), utr = UL(p, "uTerr"), uht = UL(p, "uHasTex"), ucut = UL(p, "uCut"), uhn = UL(p, "uHasNrm");
    glActiveTexture(0x84C0);
    for (int i = 0; i < sc.n; i++) {
        Obj *o = &sc.o[i]; if (!vis[i] || o->shape == SH_EMPTY) continue; int mh = mesh_of(o);
        if ((dro_filter == 1 && o->water == 1) || (dro_filter == 2 && o->water != 1)) continue;
        if (!MNT[mh] || obj_offscreen(i, mh) || !mesh_gpu(mh)) continue;
        float lr = lin2(o->col >> 16 & 255), lg = lin2(o->col >> 8 & 255), lb = lin2(o->col & 255);
        glUniformMatrix4fv(um, 1, 1, wm[i].m); glUniform1i(uid, i); glUniform1i(upl, o->shape == SH_PLANE); glUniform1f(usp, o->spec); glUniform1f(uem, o->emit); glUniform1f(umt, o->metal); glUniform1i(uwt, o->water == 1); glUniform1i(usw, o->water == 2); glUniform1i(umd, o->water);
        if (o->water == 3) { float wly = wm[i].m[7] + .19f * wm[i].m[5]; for (int j = 0; j < sc.n; j++) if (sc.o[j].water == 1 && vis[j]) { wly = wm[j].m[7]; break; } glUniform3f(utr, wm[i].m[7], wm[i].m[5], wly); }
        glBindVertexArray(G.m[mh].vao);
        for (int s = 0; s < G.m[mh].ns; s++) {
            if (!G.m[mh].count[s]) continue; int tex = slot_tex(mh, s); u32 mc = MNS[mh] > 0 ? MSL[mh][s].col : 0xffffffffu;
            if (!pre) glUniform3f(uc, lr * lin2(mc >> 16 & 255), lg * lin2(mc >> 8 & 255), lb * lin2(mc & 255));
            glUniform1i(uht, tex >= 0); glUniform1i(ucut, tex >= 0 && TX[tex].cut); if (tex >= 0) tex_gpu(tex);
            if (!pre) { int nrm = slot_nrm(mh, s); glUniform1i(uhn, nrm >= 0); if (nrm >= 0) { glActiveTexture(0x84C2); tex_gpu(nrm); glActiveTexture(0x84C0); } }
            glDrawArrays(4, G.m[mh].first[s], G.m[mh].count[s]);
        }
        if (!pre) stat_tris += MNT[mh];
    }
}
static void gpu_raster(int x0, int y0, int w, int h) {
    SMap m = sm_pass(); int shadows = m.on;
    int nps = lt.shadows && G.pprog ? (npl < NPS ? npl : NPS) : 0; if (nps) point_shadows();
    GLu p = G.prog; glUseProgram(p); glBindFramebuffer(0x8D40, G.fbo); glViewport(0, 0, w, h); glEnable(0x0B71); glDepthFunc(0x0201); glDepthMask(1);
    { float z[4] = {0}, one = 1; GLi no = -1; glClearBufferfv(0x1800, 0, z); glClearBufferiv(0x1800, 1, &no); glClearBufferfv(0x1801, 0, &one); }
    set_cam(p, x0, y0, w, h); set_lights(p);
    glActiveTexture(0x84C3); glBindTexture(0x0DE1, G.ptex); glUniform1i(UL(p, "uPS"), 3); glUniform1i(UL(p, "uNPS"), nps); glUniform1i(UL(p, "uNrm"), 2);
    glActiveTexture(0x84C1); glBindTexture(0x0DE1, G.stex); glUniform1i(UL(p, "uSm"), 1); glActiveTexture(0x84C0); glUniform1i(UL(p, "uTex"), 0);
    glUniform1i(UL(p, "uSmOn"), shadows); glUniform1i(UL(p, "uSmSt"), m.st); glUniform3f(UL(p, "uSmC"), m.c[0], m.c[1], m.c[2]);
    glUniform3f(UL(p, "uSmRt"), m.rt[0], m.rt[1], m.rt[2]); glUniform3f(UL(p, "uSmUp"), m.up[0], m.up[1], m.up[2]); glUniform1f(UL(p, "uSmK"), m.k); glUniform1f(UL(p, "uSmR"), m.R);
    glUniform1f(UL(p, "uTime"), fx_time); draw_objs(p, 0);
    glBindFramebuffer(0x8CA8, G.fbo); glBindFramebuffer(0x8CA9, G.rfbo);
    for (int a = 0; a < 2; a++) { GLe bufs[2] = {0, 0}; bufs[a] = 0x8CE0 + a; glReadBuffer(0x8CE0 + a); glDrawBuffers(2, bufs); glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, 0x4000, 0x2600); }
    glBindFramebuffer(0x8CA8, G.rfbo);
    glPixelStorei(0x0D02, W); glReadBuffer(0x8CE1); glReadPixels(0, 0, w, h, 0x8D94, 0x1404, ib + (size_t)y0 * W + x0); glPixelStorei(0x0D02, 0);
}
static void pt_env_fill(float *o, int ew, int eh, float *sunc);   /* định nghĩa trong gk_sky.h (cần mô hình khí quyển) */
#define ENV_W 64
#define ENV_H 32
static float pt_sunc[3] = {1.f, .95f, .85f};
static float fx_sh[9][3];   /* hệ số SH9 của bức xạ bầu trời, đã nhân sẵn tích chập cos (A_l/pi): irr(N) = sum c_k Y_k(N) */
static void fx_sh_calc(const float *rgb) {
    double c[9][3] = {{0}}; const double dth = 3.14159265358979 / ENV_H, dph = 6.28318530717959 / ENV_W;
    for (int j = 0; j < ENV_H; j++) { double th = (j + .5) / ENV_H * 3.14159265358979, sy = cos(th), sr = sin(th);
        for (int i = 0; i < ENV_W; i++) { double ph = ((i + .5) / ENV_W - .5) * 6.28318530717959, x = sr * cos(ph), y = sy, z = sr * sin(ph), dw = sr * dth * dph;
            double Y[9] = {.282095, .488603 * y, .488603 * z, .488603 * x, 1.092548 * x * y, 1.092548 * y * z, .315392 * (3 * z * z - 1), 1.092548 * x * z, .546274 * (x * x - y * y)};
            const float *p = rgb + 3 * ((size_t)j * ENV_W + i); for (int k = 0; k < 9; k++) for (int ch = 0; ch < 3; ch++) c[k][ch] += p[ch] * Y[k] * dw; } }
    for (int k = 0; k < 9; k++) { double a = k == 0 ? 1.0 : k < 4 ? 2.0 / 3.0 : .25; for (int ch = 0; ch < 3; ch++) fx_sh[k][ch] = (float)(c[k][ch] * a); }
}
static void pt_env_update(void) {   /* bản đồ môi trường equirect lấy từ chính bầu trời đang hiển thị: ánh sáng bầu trời, màu nắng */
    unsigned long long h = 1469598103934665603ull; h = fnv_mix(h, &lt.sky, sizeof lt.sky); h = fnv_mix(h, &lt.pit, sizeof lt.pit); h = fnv_mix(h, &lt.yaw, sizeof lt.yaw); h = fnv_mix(h, &lt.cloud, sizeof lt.cloud);
    if (G.envtex && h == G.env_sig) return;
    static float buf[ENV_W * ENV_H * 4]; static float rgb[ENV_W * ENV_H * 3]; pt_env_fill(rgb, ENV_W, ENV_H, pt_sunc);
    for (int i = 0; i < ENV_W * ENV_H; i++) { buf[4 * i] = rgb[3 * i]; buf[4 * i + 1] = rgb[3 * i + 1]; buf[4 * i + 2] = rgb[3 * i + 2]; buf[4 * i + 3] = 1.f; }
    if (!G.envtex) glGenTextures(1, &G.envtex);
    glActiveTexture(0x84C3); glBindTexture(0x0DE1, G.envtex);
    glTexImage2D(0x0DE1, 0, 0x881A, ENV_W, ENV_H, 0, 0x1908, 0x1406, buf);
    glTexParameteri(0x0DE1, 0x2801, 0x2703); glTexParameteri(0x0DE1, 0x2800, 0x2601); glTexParameteri(0x0DE1, 0x2802, 0x2901); glTexParameteri(0x0DE1, 0x2803, 0x812F);
    glGenerateMipmap(0x0DE1); fx_sh_calc(rgb);
    G.env_sig = h;
}
static unsigned long long pt_view_sig(unsigned long long geo, int w, int h) {
    unsigned long long s = geo; s = fnv_mix(s, &cam, sizeof cam); s = fnv_mix(s, &lt, sizeof lt); s = fnv_mix(s, &w, sizeof w); s = fnv_mix(s, &h, sizeof h);
    s = fnv_mix(s, PL, sizeof PL[0] * (size_t)npl); s = fnv_mix(s, &npl, sizeof npl); return s;
}
#include "gk_fx.h"
static void gpu_pathtrace(int x0, int y0, int w, int h) {   /* tích luỹ dần: mỗi khung thêm 1 mẫu; xuất ảnh thì chạy đủ số mẫu */
    if (!acc_size(w, h)) return;
    glActiveTexture(0x84C2); pt_textures(); { int gr = pt_geometry(); if (gr == 2) { g_pt_pending = 1; G.view_sig = 0; return; } if (!gr) { G.view_sig = 0; return; } }
    unsigned long long s = pt_view_sig(G.geo_sig, w, h);
    glBindFramebuffer(0x8D40, G.acc_fbo); glViewport(0, 0, w, h); glDisable(0x0B71);
    if (s != G.view_sig) { acc_clear(); G.view_sig = s; g_pt_n = 0; }
    static int batch = 1; int target = g_pt_n < PT_MAX ? g_pt_n + (g_pt_n ? batch : 1) : g_pt_n; if (target > PT_MAX) target = PT_MAX;
    if (!ov_on) { const char *e = getenv("GK_SPP"); target = e && atoi(e) > 0 ? atoi(e) : 64; if (target > 4096) target = 4096; g_pt_n = 0; acc_clear(); }
    GLu p = G.ptprog; glUseProgram(p); glBindVertexArray(G.vao0);
    set_cam(p, x0, y0, w, h); set_lights(p);
    glUniform4f(UL(p, "uSize"), (float)w, (float)h, 0, 0); glUniform1i(UL(p, "uShadows"), lt.shadows); glUniform1i(UL(p, "uBounces"), 4);
    pt_env_update(); glActiveTexture(0x84C3); glBindTexture(0x0DE1, G.envtex); glUniform1i(UL(p, "uEnv"), 3); glUniform3f(UL(p, "uSunC"), pt_sunc[0], pt_sunc[1], pt_sunc[2]);
    glActiveTexture(0x84C0); glBindTexture(0x8C2A, G.ttex[0]); glActiveTexture(0x84C1); glBindTexture(0x8C2A, G.ttex[1]); glActiveTexture(0x84C2); glBindTexture(0x8C1A, G.arr);
    glUniform1i(UL(p, "uTri"), 0); glUniform1i(UL(p, "uNode"), 1); glUniform1i(UL(p, "uArr"), 2);
    if (g_pt_n < target) {
        GLi useed = UL(p, "uSeed"); glEnable(0x0BE2); glBlendFunc(1, 1);
        double tb = now_ms(); int n0 = g_pt_n;
        while (g_pt_n < target) { glUniform1ui(useed, (GLu)g_pt_n + 1); glDrawArrays(4, 0, 3); g_pt_n++; if (!ov_on) glFinish(); }
        glDisable(0x0BE2);
        if (ov_on && n0 > 0) { glFinish(); double per = (now_ms() - tb) / (g_pt_n - n0); batch = per > 0.05 ? (int)(12.0 / per) : 16; if (batch < 1) batch = 1; if (batch > 16) batch = 16; }   /* đứng yên: nhồi nhiều mẫu mỗi khung theo ngân sách ~12 ms */
    }
    pt_resolve();
    g_pt_pending = ov_on && g_pt_n < PT_MAX;
}
static int gpu_render(int x0, int y0, int x1, int y1) {
    int w = x1 - x0, h = y1 - y0; g_pt_pending = 0;
    if (w < 1 || h < 1 || !gpu_init() || !ctx_current()) return 0;
    if (G.mgen != mesh_gen) { mesh_gpu_free(); G.mgen = mesh_gen; }
    if ((size_t)w * h > G.npix) { free(G.pix); G.npix = (size_t)w * h; G.pix = malloc(G.npix * 4); if (!G.pix) { G.npix = 0; return 0; } }
    while (glGetError()) {}
    if (!fbo_size(w, h)) return gpu_fail("FBO khong ho tro");
    int pt = g_render == R_PT && G.ptprog && G.dnprog;
    static int live = -1; if (live < 0) live = getenv("GK_PT_LIVE") != NULL;
    if (pt && ov_on && g_interact && !live) { pt = 0; g_pt_pending = 1; G.view_sig = 0; G.ras_sig = 0; }   /* đang kéo/xoay/phát: vẽ raster cho mượt như Unity, dừng tay thì path trace tích luỹ */
    int skip = 0;
    if (pt && ov_on && G.ras_sig && G.view_sig) { unsigned long long vs = pt_view_sig(pt_geo_sig(), w, h); skip = vs == G.view_sig && vs == G.ras_sig; }   /* đang tích luỹ mẫu, góc nhìn không đổi: id-buffer cũ vẫn đúng */
    if (getenv("GK_FXDEBUG")) fprintf(stderr, "FX: pt=%d render=%d on=%d\n", pt, g_render, fxc.on);
    fx_time = ptime; fx_used = 0; if (!pt && g_render == R_GPU && fxc.on && fx_init()) { if (!fx_raster(x0, y0, w, h)) { fx_used = 0; if (getenv("GK_FXDEBUG")) fprintf(stderr, "FX: fx_raster that bai\n"); } }
    if (!fx_used && !skip) gpu_raster(x0, y0, w, h);   /* id-buffer (bấm chọn, viền chọn) */
    if (pt) { gpu_pathtrace(x0, y0, w, h); pt = G.view_sig != 0; G.ras_sig = pt ? G.view_sig : 0; }
    glBindFramebuffer(0x8CA8, pt ? G.out_fbo : fx_used ? FX.foutfbo : G.rfbo); glReadBuffer(0x8CE0);
    glReadPixels(0, 0, w, h, 0x80E1, 0x1401, G.pix);
    GLe err = glGetError(); if (err) { char b[48]; snprintf(b, sizeof b, "loi OpenGL 0x%x", err); return gpu_fail(b); }
    composite(x0, y0, w, h);
    return 1;
}
static void gpu_cycle(void) {   /* CPU -> GPU -> Path trace -> CPU */
    int next = (g_render + 1) % R_N;
    if (next != R_CPU && !gpu_init()) { g_render = R_CPU; set_msg("NO GPU: %s", G.why); return; }
    if (next == R_PT && !(G.ptprog && G.dnprog)) next = R_CPU;
    g_render = next; g_pt_pending = 0; G.view_sig = 0; vp_force = 1;
    if (next == R_CPU) set_msg("RENDER: CPU"); else set_msg("RENDER: %s - %.50s", RNAME[next], G.name);
}
