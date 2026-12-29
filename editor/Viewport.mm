#import "Viewport.h"
#include <OpenGL/gl3.h>
#include <algorithm>
#include <iostream>
#include <unordered_map>
#include <unordered_set>

using namespace studio;
namespace {
const char *vertex=R"gl(#version 150
in vec3 position, normal;
uniform mat4 vp, model, light;
out vec3 N, P, sun;
void main() {
    vec4 world=model*vec4(position,1.);
    N=transpose(inverse(mat3(model)))*normal;
    P=world.xyz;
    sun=(light*world).xyz*.5+.5;
    gl_Position=vp*world;
}
)gl";

const char *fragment=R"gl(#version 150
in vec3 N,P,sun;
uniform vec3 albedo,eye,lamp;
uniform float metal,roughness,selected;
uniform int pass;
uniform sampler2D depthMap;
out vec4 color;
void main() {
    if (pass!=0) { color=vec4(albedo,1.); return; }
    vec3 n=normalize(N), v=normalize(eye-P);
    if (dot(v,n)<0.) n=-n;
    float ndl=max(dot(n,lamp),0.), shade=0.;
    float bias=max(.00009,.00042*(1.-ndl));
    for (int i=-1;i<=1;i++) for(int j=-1;j<=1;j++)
        shade+=step(sun.z-bias,texture(depthMap,sun.xy+vec2(i,j)/2048.).r)/9.;
    if (any(lessThan(sun,vec3(0.))) || any(greaterThan(sun,vec3(1.)))) shade=1.;
    vec3 ambient=mix(vec3(.18,.14,.10),vec3(.29,.36,.48),.5+.5*n.y);
    vec3 direct=vec3(1.28,1.12,.92)*ndl*shade;
    float r=clamp(roughness,.05,1.);
    float spec=pow(max(dot(normalize(v+lamp),n),0.),mix(180.,5.,r*r));
    vec3 refl=reflect(-v,n);
    vec3 env=mix(vec3(.45,.27,.14),vec3(.50,.68,.93),smoothstep(-.3,.5,refl.y));
    env+=vec3(.65)*pow(max(refl.y,0.),4.);
    vec3 linear=albedo*mix(ambient+direct,env+.27*direct,metal)
        +mix(vec3(.045),albedo,metal)*spec*shade*(1.1+1.8*(1.-r));
    float rim=pow(1.-clamp(dot(n,v),0.,1.),3.);
    linear+=selected*(.065+.7*rim)*vec3(.19,.95,.75);
    color=vec4(pow(linear/(1.+linear*.56),vec3(1./2.2)),1.);
}
)gl";

GLuint compile(GLenum type,const char *text) {
    GLuint id=glCreateShader(type);
    glShaderSource(id,1,&text,nullptr);
    glCompileShader(id);
    GLint ok=0;
    glGetShaderiv(id,GL_COMPILE_STATUS,&ok);
    if (!ok) {
        char message[2048]={};
        glGetShaderInfoLog(id,sizeof(message),nullptr,message);
        glDeleteShader(id);
        throw std::runtime_error(message);
    }
    return id;
}

struct Buffer {
    GLuint vao=0,vbo=0,ibo=0;
    GLsizei count=0;
    Vec center{};
    double radius=1;
    void upload(const Mesh &m) {
        if (m.vertices.empty() || m.indices.empty()) throw std::runtime_error("empty mesh");
        Vec lo{1e30,1e30,1e30}, hi=lo*(-1);
        for (const auto &v:m.vertices) {
            lo={std::min(lo.x,double(v.x)),std::min(lo.y,double(v.y)),std::min(lo.z,double(v.z))};
            hi={std::max(hi.x,double(v.x)),std::max(hi.y,double(v.y)),std::max(hi.z,double(v.z))};
        }
        center=(lo+hi)*.5; radius=(hi-lo).length()*.5;
        count=static_cast<GLsizei>(m.indices.size());
        glGenVertexArrays(1,&vao); glBindVertexArray(vao);
        glGenBuffers(1,&vbo); glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER,m.vertices.size()*sizeof(Vertex),m.vertices.data(),GL_STATIC_DRAW);
        glGenBuffers(1,&ibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,m.indices.size()*sizeof(uint32_t),m.indices.data(),GL_STATIC_DRAW);
        for (int i=0;i<2;++i) {
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),
                                  reinterpret_cast<const GLvoid *>(i*3*sizeof(float)));
        }
        glBindVertexArray(0);
        if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("OpenGL buffer allocation failed");
    }
    void release() {
        glDeleteVertexArrays(1,&vao); glDeleteBuffers(1,&vbo); glDeleteBuffers(1,&ibo);
        *this={};
    }
};

struct Renderer {
    GLuint program=0,shadow=0,fbo=0,emptyMap=0;
    GLint vp,model,light,pass,albedo,metal,roughness,selected,eye,lamp;
    std::unordered_map<std::string,Buffer> buffers;
    std::vector<Item> scene;
    Camera camera, saved;
    Vec direction{-.63,.74,-.31}, delta{};
    bool dirty=true;
    int width=1,height=1,x=0,y=0;
    size_t missing=0,triangles=0,drawables=0;
    Matrix sunlight;

    void start() {
        if (program) return;
        auto vs=compile(GL_VERTEX_SHADER,vertex), fs=compile(GL_FRAGMENT_SHADER,fragment);
        program=glCreateProgram();
        glAttachShader(program,vs); glAttachShader(program,fs);
        glBindAttribLocation(program,0,"position"); glBindAttribLocation(program,1,"normal");
        glLinkProgram(program);
        glDeleteShader(vs); glDeleteShader(fs);
        GLint ok;
        glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if (!ok) throw std::runtime_error("OpenGL program link failed");
        vp=loc("vp"); model=loc("model"); light=loc("light"); pass=loc("pass");
        albedo=loc("albedo"); metal=loc("metal"); roughness=loc("roughness");
        selected=loc("selected"); eye=loc("eye"); lamp=loc("lamp");
        // Keep the sampler complete while the real depth image is a draw target.
        glGenTextures(1,&emptyMap); glBindTexture(GL_TEXTURE_2D,emptyMap);
        const GLubyte white=255;
        glTexImage2D(GL_TEXTURE_2D,0,GL_R8,1,1,0,GL_RED,GL_UNSIGNED_BYTE,&white);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glGenTextures(1,&shadow); glBindTexture(GL_TEXTURE_2D,shadow);
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,2048,2048,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glGenFramebuffers(1,&fbo);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,shadow,0);
        glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("OpenGL shadow buffer unavailable");
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glDisable(GL_DITHER);
        glEnable(GL_DEPTH_TEST);
    }
    GLint loc(const char *s) { return glGetUniformLocation(program,s); }
    void clear() {
        for (auto &entry:buffers) entry.second.release();
        buffers.clear();
    }
    void close() {
        clear();
        glDeleteTextures(1,&shadow); glDeleteTextures(1,&emptyMap);
        glDeleteFramebuffers(1,&fbo); glDeleteProgram(program);
        program=shadow=emptyMap=fbo=0;
    }
    static void vector(GLint id,Vec v) { glUniform3f(id,v.x,v.y,v.z); }
    static void matrix(GLint id,const Matrix &m) {
        GLfloat v[16];
        std::copy(m.m.begin(),m.m.end(),v);
        glUniformMatrix4fv(id,1,GL_FALSE,v);
    }
    void load(const Document &doc,const std::filesystem::path &dir,bool reset) {
        if (reset) clear();
        scene=items(doc,dir);
        std::unordered_set<std::string> used;
        for (const auto &obj:scene) used.insert(obj.key);
        for (auto it=buffers.begin();it!=buffers.end();) {
            if (used.count(it->first)) { ++it; continue; }
            it->second.release(); it=buffers.erase(it);
        }
        missing=triangles=drawables=0;
        for (const auto &obj:scene) {
            auto [it,added]=buffers.try_emplace(obj.key);
            if (added) {
                try { it->second.upload(obj.load()); }
                catch (const std::exception &e) {
                    it->second.release();
                    std::cerr<<obj.key<<": "<<e.what()<<'\n';
                }
            }
            const auto count=it->second.count;
            if (!count) ++missing;
            else { triangles+=count/3; ++drawables; }
        }
        const auto previous=saved.placement();
        saved=Camera{};
        direction=Vec{-.63,.74,-.31}.unit({0,1,0});
        for (const auto &node:doc.nodes()) {
            if (!node.active()) continue;
            if (node.type=="vxCamera") saved=Camera::from(node,dir);
            if (node.type=="vxDome") {
                // A fixed studio key rotates with dome yaw. This is a modeling view.
                const auto a=(number(node,"yaw",188)-188)*.0174532925199433;
                direction={-.60143*std::cos(a)-.296755*std::sin(a),.741767,
                            .60143*std::sin(a)-.296755*std::cos(a)};
            }
        }
        if (reset || saved.placement().m!=previous.m) camera=saved;
        else { camera.tanX=saved.tanX; camera.tanY=saved.tanY; }
        dirty=true;
    }
    double radius(const Item &o,const Buffer &b) const {
        return b.radius*std::max({o.model.axis(0).length(),o.model.axis(1).length(),o.model.axis(2).length()});
    }
    void frame(NSInteger index) {
        for (const auto &obj:scene) if (NSInteger(obj.node)==index) {
            const auto &b=buffers.at(obj.key);
            camera.pivot=obj.model.point(b.center);
            camera.distance=std::max(.01,1.05*radius(obj,b)/std::min(camera.tanX,camera.tanY));
        }
    }
    void geometry(int mode,NSInteger index) {
        glUniform1i(pass,mode);
        GLuint last=0;
        for (const auto &obj:scene) {
            const auto &b=buffers.at(obj.key);
            if (!b.count) continue;
            const bool focus=NSInteger(obj.node)==index;
            Matrix m=obj.model;
            if (focus) m.set(3,m.axis(3)+delta);
            matrix(model,m);
            if (mode==1) {
                const auto id=obj.node+1;
                glUniform3f(albedo,(id&255)/255.f,((id>>8)&255)/255.f,((id>>16)&255)/255.f);
            } else if (mode==0) {
                vector(albedo,obj.color);
                glUniform1f(metal,obj.metal); glUniform1f(roughness,obj.roughness);
                glUniform1f(selected,focus);
            }
            if (b.vao!=last) { glBindVertexArray(b.vao); last=b.vao; }
            glDrawElements(GL_TRIANGLES,b.count,GL_UNSIGNED_INT,nullptr);
        }
        glBindVertexArray(0);
    }
    void shadows(NSInteger index) {
        Camera key;
        key.forward=direction*(-1);
        key.pivot=saved.pivot;
        const double span=std::max(.1,saved.distance*std::max(1.,saved.tanX)*1.55);
        key.distance=3*span;
        Matrix ortho;
        ortho.m[0]=ortho.m[5]=1/span;
        ortho.m[10]=-1/(3*span); ortho.m[14]=-1;
        sunlight=ortho*key.view();
        glBindTexture(GL_TEXTURE_2D,emptyMap);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glViewport(0,0,2048,2048);
        glClear(GL_DEPTH_BUFFER_BIT);
        matrix(vp,sunlight);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.5,2);
        geometry(2,index);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        dirty=false;
    }
    void draw(NSSize size, NSInteger index, bool wire, bool pick) {
        glUseProgram(program);
        if (dirty && !pick) shadows(index);
        const double aspect=camera.tanX/camera.tanY;
        width=std::max(1,int(std::min(size.width,size.height*aspect)));
        height=std::max(1,int(std::min(size.height,size.width/aspect)));
        x=(size.width-width)/2; y=(size.height-height)/2;
        glViewport(x,y,width,height);
        glClearColor(0,0,0,1);
        if (!pick) glClearColor(.066,.073,.084,1);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        if (!pick) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(x,y,width,height);
            glClearColor(.56,.69,.79,1); glClear(GL_COLOR_BUFFER_BIT);
            glDisable(GL_SCISSOR_TEST);
        }
        const auto nearZ=std::max(.0001,camera.distance*.0005);
        matrix(vp,camera.projection(nearZ,std::max(500.,camera.distance*200))*camera.view());
        matrix(light,sunlight);
        vector(eye,camera.eye()); vector(lamp,direction);
        glBindTexture(GL_TEXTURE_2D,shadow);
        if (wire && !pick) glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);
        geometry(pick?1:0,index);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        glUseProgram(0);
    }
};
} // namespace

@implementation Viewport {
    Renderer _gl;
    NSPoint _start, _last;
    NSInteger _gesture;
    NSString *_error;
}

- (instancetype)initWithFrame:(NSRect)rect {
    NSOpenGLPixelFormatAttribute attrs[]={
        NSOpenGLPFAOpenGLProfile,NSOpenGLProfileVersion3_2Core,
        NSOpenGLPFAAccelerated, NSOpenGLPFADoubleBuffer, NSOpenGLPFAColorSize,24,
        NSOpenGLPFADepthSize,24,0};
    NSOpenGLPixelFormat *format=[[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];
    if (!format) return nil;
    self=[super initWithFrame:rect pixelFormat:format];
    if (self) { _selected=-1; self.wantsBestResolutionOpenGLSurface=YES; }
    return self;
}
- (void)dealloc {
    [self.openGLContext makeCurrentContext];
    _gl.close();
}
- (BOOL)acceptsFirstResponder { return YES; }
- (NSSize)drawable { return [self convertRectToBacking:self.bounds].size; }
- (void)reshape { [super reshape]; self.needsDisplay=YES; }
- (NSString *)summary {
    if (_error) return _error;
    NSString *extra=_gl.missing?[NSString stringWithFormat:@"    ·    %zu unavailable",_gl.missing]:@"";
    return [NSString stringWithFormat:@"%zu objects    ·    %@ triangles%@",_gl.drawables,
        [NSNumberFormatter localizedStringFromNumber:@(_gl.triangles) numberStyle:NSNumberFormatterDecimalStyle],extra];
}
- (void)load:(const Document &)doc directory:(const std::filesystem::path &)dir reset:(BOOL)reset {
    [self.openGLContext makeCurrentContext];
    try {
        _gl.start();
        _gl.load(doc,dir,reset);
        _error=nil;
    } catch (const std::exception &e) {
        _gl.close();
        _error=[NSString stringWithUTF8String:e.what()];
        NSLog(@"OpenGL: %@",_error);
    }
    self.needsDisplay=YES;
}
- (void)drawRect:(NSRect)dirty {
    if (!_gl.program || _error) return;
    [self.openGLContext makeCurrentContext];
    _gl.draw(self.drawable,_selected,_wireframe,false);
    [self.openGLContext flushBuffer];
}
- (BOOL)snapshot:(NSString *)path {
    if (!_gl.program || _error || !_gl.drawables) return NO;
    [self.openGLContext makeCurrentContext];
    _gl.draw(self.drawable,_selected,_wireframe,false);
    const auto w=_gl.width, h=_gl.height;
    std::vector<unsigned char> pixels(size_t(w)*h*4);
    glReadPixels(_gl.x,_gl.y,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    if (glGetError()!=GL_NO_ERROR) return NO;
    auto rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:w pixelsHigh:h
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bytesPerRow:w*4 bitsPerPixel:32];
    for (int i=0;i<h;++i)
        memcpy(rep.bitmapData+4*w*i,pixels.data()+4*w*(h-1-i),4*w);
    return [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
}
- (void)frameSelection:(id)sender { _gl.frame(_selected); self.needsDisplay=YES; }
- (void)cameraView:(id)sender { _gl.camera=_gl.saved; self.needsDisplay=YES; }
- (void)applyView:(id)sender { [self.editor storeCamera:_gl.camera.placement()]; }
- (void)keyDown:(NSEvent *)e {
    if ([e.charactersIgnoringModifiers.lowercaseString isEqual:@"f"]) [self frameSelection:nil];
    else if ([e.charactersIgnoringModifiers.lowercaseString isEqual:@"c"]) [self cameraView:nil];
    else [super keyDown:e];
}
- (void)mouseDown:(NSEvent *)e {
    if (![self.window makeFirstResponder:self] || !_gl.program || _error) return;
    _start=_last=[self convertPoint:e.locationInWindow fromView:nil];
    _gesture=1;
    if (e.buttonNumber==1 || (e.modifierFlags & NSEventModifierFlagShift)) _gesture=2;
    else if (e.modifierFlags & NSEventModifierFlagOption) {
        _gesture=0;
        for (const auto &obj:_gl.scene)
            if (NSInteger(obj.node)==_selected && obj.type!="vxPlane" && _gl.buffers.at(obj.key).count)
                _gesture=3;
        if (!_gesture) NSBeep();
    }
}
- (void)selectAtStart {
        auto p=[self convertPointToBacking:_start];
        [self.openGLContext makeCurrentContext];
        _gl.draw(self.drawable,_selected,false,true);
        unsigned char rgb[4]={};
        glReadPixels(int(p.x),int(p.y),1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgb);
        NSInteger index=rgb[0]+256*rgb[1]+65536*rgb[2]-1;
        if (index>=0) [self.editor pick:index];
        self.needsDisplay=YES;
}
- (void)mouseDragged:(NSEvent *)e {
    const auto p=[self convertPoint:e.locationInWindow fromView:nil];
    auto &c=_gl.camera;
    const double width=[self convertSizeFromBacking:NSMakeSize(_gl.width,1)].width;
    const double scale=2*c.tanX*c.distance/std::max(1.,width);
    const auto base=_gesture==3?_start:_last;
    const double dx=p.x-base.x, dy=p.y-base.y;
    const auto offset=(c.right()*dx+c.right().cross(c.forward)*dy)*scale;
    if (_gesture==1) {
        if (std::hypot(p.x-_start.x,p.y-_start.y)<3) return;
        _gesture=4;
    }
    if (_gesture==2) c.pivot=c.pivot-offset;
    else if (_gesture==3) { _gl.delta=offset; _gl.dirty=true; }
    else if (_gesture==4) c.orbit(.006*dx,.006*dy);
    _last=p;
    self.needsDisplay=YES;
}
- (void)mouseUp:(NSEvent *)e {
    if (_gesture==1) [self selectAtStart];
    const auto delta=_gl.delta;
    _gl.delta={}; _gesture=0;
    if (delta.length()>0) {
        _gl.dirty=true;
        [self.editor moveSelection:delta];
        self.needsDisplay=YES;
    }
}
- (void)rightMouseDown:(NSEvent *)e { [self mouseDown:e]; }
- (void)rightMouseDragged:(NSEvent *)e { [self mouseDragged:e]; }
- (void)rightMouseUp:(NSEvent *)e { [self mouseUp:e]; }
- (void)scrollWheel:(NSEvent *)e {
    const double speed=e.hasPreciseScrollingDeltas?.007:.11;
    _gl.camera.distance=std::clamp(_gl.camera.distance*std::exp(-e.scrollingDeltaY*speed),.001,1e6);
    self.needsDisplay=YES;
}
@end
