#import "Viewport.h"
#import "GizmoOverlay.h"
#include "FocusPick.h"
#include <OpenGL/gl3.h>
#include <algorithm>
#include <iostream>
#include <unordered_map>
#include <unordered_set>

using namespace studio;
namespace {
using Grip=studio::Handle;
enum class Gesture { Idle, Pick, Pan, Translate, Orbit, Transform };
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
    Vec center{}, halfSize{};
    void upload(const Mesh &m) {
        if (m.vertices.empty() || m.indices.empty()) throw std::runtime_error("empty mesh");
        Vec lo{1e30,1e30,1e30}, hi=lo*(-1);
        for (const auto &v:m.vertices) {
            lo={std::min(lo.x,double(v.x)),std::min(lo.y,double(v.y)),std::min(lo.z,double(v.z))};
            hi={std::max(hi.x,double(v.x)),std::max(hi.y,double(v.y)),std::max(hi.z,double(v.z))};
        }
        center=(lo+hi)*.5; halfSize=(hi-lo)*.5;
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
    Matrix savedPose;
    Drag drag;
    Vec direction{-.63,.74,-.31}, delta{};
    bool dirty=true, solo=false;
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
        // Count unresolved placements even when no valid mesh could be loaded.
        for (const auto &node:doc.nodes())
            if (node.active() && node.type=="vxInstance") ++missing;
        for (const auto &obj:scene) {
            if (doc.nodes()[obj.node].type=="vxInstance") --missing;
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
        drawableIndex.assign(doc.nodes().size(),scene.size());
        for (size_t i=0;i<scene.size();i++)
            if (buffers.at(scene[i].key).count) drawableIndex[scene[i].node]=i;
        const auto previous=savedPose;
        const bool throughCamera=camera.placement().m==saved.placement().m;
        savedPose=Matrix{};
        saved=Camera{};
        direction=Vec{-.63,.74,-.31}.unit({0,1,0});
        for (const auto &node:doc.nodes()) {
            if (!node.active()) continue;
            if (node.type=="vxCamera") {
                saved=Camera::from(node,dir);
                savedPose=Matrix::from(node);
            }
            if (node.type=="vxDome") {
                // A fixed studio key rotates with dome yaw. This is a modeling view.
                const auto a=(number(node,"yaw",188)-188)*.0174532925199433;
                direction={-.60143*std::cos(a)-.296755*std::sin(a),.741767,
                            .60143*std::sin(a)-.296755*std::cos(a)};
            }
        }
        if (reset || throughCamera || savedPose.m!=previous.m) camera=saved;
        else { camera.tanX=saved.tanX; camera.tanY=saved.tanY; }
        dirty=true;
    }
    // Indices refer to document nodes, not mesh buffers. Placements sharing
    // one buffer still have independent picking IDs and transforms.
    std::vector<size_t> drawableIndex, members;
    std::vector<bool> marked;
    Group group;
    Item widget;
    const Item *drawable(size_t node) const {
        if (node>=drawableIndex.size() || drawableIndex[node]>=scene.size()) return nullptr;
        return &scene[drawableIndex[node]];
    }
    void select(NSIndexSet *nodes) {
        if (solo) dirty=true;
        marked.assign(drawableIndex.size(),false);
        members.clear();
        group={};
        for (auto i=nodes.firstIndex;i!=NSNotFound;i=[nodes indexGreaterThanIndex:i]) {
            auto obj=drawable(i);
            if (!obj || (nodes.count>1 && obj->type=="vxPlane")) continue;
            members.push_back(i);
            marked[i]=true;
            group.add(*obj,buffers.at(obj->key).center);
        }
        if (group.count>1) widget=group.widget();
    }
    const Item *target() const {
        if (members.empty()) return nullptr;
        return members.size()>1 ? &widget : drawable(members.front());
    }
    Vec localCenter() const {
        return members.size()==1 ? buffers.at(target()->key).center : Vec{};
    }
    void frame() {
        if (members.empty()) return;
        camera.pivot=group.pivot();
        const Vec right=camera.right(), up=right.cross(camera.forward);
        double fit=.01;
        for (auto i:members) {
            const auto &obj=*drawable(i);
            const auto &b=buffers.at(obj.key);
            // Fit the eight transformed corners against the actual camera gate.
            // This includes perspective depth and handles rotated, sheared meshes.
            for (unsigned mask=0;mask<8;++mask) {
                const auto r=b.halfSize;
                const Vec corner{mask&1?r.x:-r.x,mask&2?r.y:-r.y,mask&4?r.z:-r.z};
                const Vec p=obj.model.point(b.center+corner)-camera.pivot;
                const double depth=p.dot(camera.forward);
                const double extent=std::max(std::abs(p.dot(right))/camera.tanX,
                                             std::abs(p.dot(up))/camera.tanY);
                fit=std::max({fit,1.08*extent-depth,.001-1.001*depth});
            }
        }
        camera.distance=fit;
    }
    Matrix preview(const Item &obj) const {
        if (drag.active())
            return members.size()>1 ? group.preview(obj,drag.preview,drag.gizmo.tool) : drag.preview;
        Matrix m=obj.model;
        m.set(3,m.axis(3)+delta);
        return m;
    }
    PlacementEdits changes() const {
        PlacementEdits edits;
        edits.reserve(members.size());
        for (auto i:members) edits.emplace_back(i,preview(*drawable(i)));
        return edits;
    }
    void geometry(int mode) {
        glUniform1i(pass,mode);
        GLuint last=0;
        for (const auto &obj:scene) {
            const bool focus=marked[obj.node];
            if (solo && !focus) continue;
            const auto &b=buffers.at(obj.key);
            if (!b.count) continue;
            matrix(model,focus?preview(obj):obj.model);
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
    void shadows() {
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
        geometry(2);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        dirty=false;
    }
    void draw(NSSize size, bool wire, bool pick) {
        glUseProgram(program);
        if (dirty && !pick) shadows();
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
        geometry(pick?1:0);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        glUseProgram(0);
    }
};
} // namespace

@implementation Viewport {
    Renderer _gl;
    NSPoint _start, _last;
    Gesture _gesture;
    BOOL _extendPick, _panOnDrag;
    GizmoOverlay *_overlay;
    NSTrackingArea *_tracking;
    NSString *_error;
    NSUInteger _focusTicket;
    BOOL _measuring;
    NSString *_focusHint;
    dispatch_queue_t _focusQueue;
}

- (instancetype)initWithFrame:(NSRect)rect {
    NSOpenGLPixelFormatAttribute attrs[]={
        NSOpenGLPFAOpenGLProfile,NSOpenGLProfileVersion3_2Core,
        NSOpenGLPFAAccelerated, NSOpenGLPFADoubleBuffer, NSOpenGLPFAColorSize,24,
        NSOpenGLPFADepthSize,24,0};
    NSOpenGLPixelFormat *format=[[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];
    if (!format) return nil;
    self=[super initWithFrame:rect pixelFormat:format];
    if (self) { _selectionIndexes=[NSIndexSet indexSet]; self.wantsBestResolutionOpenGLSurface=YES; }
    return self;
}
- (void)dealloc {
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [self.openGLContext makeCurrentContext];
    _gl.close();
}
- (BOOL)acceptsFirstResponder { return YES; }
- (NSSize)drawable { return [self convertRectToBacking:self.bounds].size; }
- (void)reshape { [super reshape]; [self cancelDrag:nil]; self.needsDisplay=YES; }
- (NSString *)summary {
    if (_error) return _error;
    NSString *extra=_gl.missing?[NSString stringWithFormat:@"    ·    %zu unavailable",_gl.missing]:@"";
    return [NSString stringWithFormat:@"%zu objects    ·    %@ triangles%@",_gl.drawables,
        [NSNumberFormatter localizedStringFromNumber:@(_gl.triangles) numberStyle:NSNumberFormatterDecimalStyle],extra];
}
- (void)load:(const Document &)doc directory:(const std::filesystem::path &)dir reset:(BOOL)reset {
    self.pickingFocus=NO;
    [self cancelDrag:nil];
    [self.openGLContext makeCurrentContext];
    try {
        _gl.start();
        _gl.load(doc,dir,reset);
        _gl.select(_selectionIndexes);
        _error=nil;
    } catch (const std::exception &e) {
        _gl.close();
        _error=[NSString stringWithUTF8String:e.what()];
        NSLog(@"OpenGL: %@",_error);
    }
    self.needsDisplay=YES;
}
- (void)drawRect:(NSRect)dirty {
    if (!_gl.program || _error) { _overlay.hidden=YES; return; }
    [self.openGLContext makeCurrentContext];
    _gl.draw(self.drawable,_wireframe,false);
    [self.openGLContext flushBuffer];
    [self refreshGizmo];
}
- (BOOL)snapshot:(NSString *)path {
    if (!_gl.program || _error || !_gl.drawables) return NO;
    [self.openGLContext makeCurrentContext];
    _gl.draw(self.drawable,_wireframe,false);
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
- (void)attachOverlay {
    _overlay=[[GizmoOverlay alloc] initWithFrame:self.frame];
    _overlay.autoresizingMask=self.autoresizingMask;
    _overlay.wantsLayer=YES;
    _overlay->highlight=Grip::None;
    [self.superview addSubview:_overlay positioned:NSWindowAbove relativeTo:self];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(cancelDrag:)
        name:NSWindowDidResignKeyNotification object:self.window];
}
- (const Item *)selection {
    return _error || !_gl.program ? nullptr : _gl.target();
}
- (BOOL)canGroup:(NSUInteger)node {
    auto obj=_gl.drawable(node);
    return !_error && obj && obj->type!="vxPlane";
}
- (Vec)selectionCenter { return [self selection]?_gl.localCenter():Vec{}; }
- (Vec)groupPivot { return _gl.group.pivot(); }
- (BOOL)uniformGroup { return _gl.group.count>1 && _gl.group.uniformOnly; }
- (Gizmo)project:(const Item &)obj {
    NSRect gate=[self convertRectFromBacking:NSMakeRect(_gl.x,_gl.y,_gl.width,_gl.height)];
    auto g=Gizmo::project(obj,_gl.localCenter(),_gl.camera,
        gate.origin.x,gate.origin.y,gate.size.width,gate.size.height,_tool);
    if (_tool==Tool::Scale && [self uniformGroup])
        for (auto &a:g.axes) a.visible=false;
    return g;
}
- (void)refreshGizmo {
    if (!_overlay) return;
    auto &g=_overlay->widget;
    auto &d=_gl.drag;
    const auto *obj=[self selection];
    NSString *message=nil;
    g={};
    if (_pickingFocus) {
        message=_measuring?@"Measuring surface…    ·    Esc cancel":
            (_focusHint ?: @"Pick focus    ·    Click a visible surface    ·    Esc cancel");
    } else if (d.active()) {
        g=d.gizmo;
        _overlay->highlight=d.handle;
        NSString *axis=d.handle==Grip::Center?@"XYZ":@[@"X",@"Y",@"Z"][int(d.handle)];
        if (_tool==Tool::Move) {
            Item moving=*obj;
            moving.model=d.preview;
            g=[self project:moving];
            if (d.handle==Grip::Center) axis=@"in view";
            message=[NSString stringWithFormat:@"Move %@    %+.3f",axis,d.value];
        } else if (_tool==Tool::Rotate) {
            message=[NSString stringWithFormat:@"Rotate %@    %+.1f°",axis,d.value*180/M_PI];
        } else {
            if (g.cylinder && (d.handle==Grip::X || d.handle==Grip::Z)) axis=@"radius";
            message=[NSString stringWithFormat:@"Scale %@    %.3f×",axis,d.value];
        }
        message=[message stringByAppendingString:@"      ⇧ Snap    Esc Cancel"];
    } else if (obj && _tool!=Tool::Select && _gesture!=Gesture::Translate) {
        g=[self project:*obj];
        if (obj->type=="vxPlane") message=@"Edit the plane in the inspector";
        else if (_tool==Tool::Rotate && (obj->type=="vxSphere" || obj->type=="vxCylinder" || obj->type=="vxGrid"))
            message=@"This primitive supports Move and Scale";
        else if (!g.visible()) message=@"Pivot outside view    ·    F to frame";
        else if (_tool==Tool::Scale && !g.axes[0].visible) message=@"Drag the white square to resize";
        auto p=[self convertPoint:self.window.mouseLocationOutsideOfEventStream fromView:nil];
        _overlay->highlight=g.hit({p.x,p.y});
    }
    if (_gl.group.count>1) {
        NSString *count=[NSString stringWithFormat:@"%zu selected",_gl.group.count];
        message=message ? [count stringByAppendingFormat:@"    ·    %@",message] : count;
    }
    _overlay->readout=message;
    _overlay.hidden=!g.visible() && !message;
    _overlay.needsDisplay=YES;
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (_tracking) [self removeTrackingArea:_tracking];
    _tracking=[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseMoved|
        NSTrackingMouseEnteredAndExited|NSTrackingActiveInKeyWindow|NSTrackingInVisibleRect owner:self userInfo:nil];
    [self addTrackingArea:_tracking];
}
- (void)mouseMoved:(NSEvent *)e {
    if (!_overlay || _gesture!=Gesture::Idle) return;
    auto p=[self convertPoint:e.locationInWindow fromView:nil];
    [_overlay hover:_overlay->widget.hit({p.x,p.y})];
}
- (void)mouseExited:(NSEvent *)e { if (!_gl.drag.active()) [_overlay hover:Grip::None]; }
- (void)cancelDrag:(id)sender {
    if (_gesture==Gesture::Idle) return;
    if (_gl.drag.active() || _gesture==Gesture::Translate) _gl.dirty=true;
    _gesture=Gesture::Idle; _gl.drag={}; _gl.delta={};
    self.needsDisplay=YES;
}
- (void)cancelOperation:(id)sender {
    self.pickingFocus=NO;
    [self cancelDrag:sender];
}
- (void)setPickingFocus:(BOOL)armed {
    if (_pickingFocus==armed) return;
    [self cancelDrag:nil];
    ++_focusTicket;
    _pickingFocus=armed;
    _measuring=NO;
    _focusHint=nil;
    [self.window invalidateCursorRectsForView:self];
    [self refreshGizmo];
    self.needsDisplay=YES;
}
- (void)resetCursorRects {
    [super resetCursorRects];
    if (_pickingFocus) [self addCursorRect:self.visibleRect cursor:NSCursor.crosshairCursor];
}
- (void)setSelectionIndexes:(NSIndexSet *)nodes {
    [self cancelDrag:nil];
    _selectionIndexes=[nodes copy];
    if (_gl.program && !_error) _gl.select(_selectionIndexes);
    self.needsDisplay=YES;
}
- (BOOL)canSolo { return [self selection]!=nullptr; }
- (BOOL)solo { return _gl.solo; }
- (void)setSolo:(BOOL)solo {
    [self cancelDrag:nil];
    _gl.solo=solo && self.canSolo;
    _gl.dirty=true;
    self.needsDisplay=YES;
}
- (void)setTool:(Tool)tool {
    self.pickingFocus=NO;
    [self cancelDrag:nil];
    _tool=tool;
    self.needsDisplay=YES;
}
- (void)frameSelection:(id)sender { [self cancelDrag:nil]; _gl.frame(); self.needsDisplay=YES; }
- (void)cameraView:(id)sender { [self cancelDrag:nil]; _gl.camera=_gl.saved; self.needsDisplay=YES; }
- (void)applyView:(id)sender { [self.editor storeCamera:_gl.camera.placement()]; }
- (BOOL)handleShortcut:(NSEvent *)e {
    if (e.modifierFlags & (NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption)) return NO;
    NSString *key=e.charactersIgnoringModifiers.lowercaseString;
    if (e.keyCode==53) [self cancelOperation:nil];
    else if ([key isEqual:@"p"]) { if (!e.isARepeat) [self.editor pickFocus:nil]; }
    else if ([key isEqual:@"s"]) { if (!e.isARepeat) [self.editor toggleSolo:nil]; }
    else if ([key isEqual:@"f"]) [self frameSelection:nil];
    else if ([key isEqual:@"c"]) [self cameraView:nil];
    else {
        auto index=[@[@"q",@"w",@"e",@"r"] indexOfObject:key];
        if (index!=NSNotFound) [self.editor chooseTool:Tool(index)];
        else return NO;
    }
    return YES;
}
- (void)keyDown:(NSEvent *)e {
    if (![self handleShortcut:e]) [super keyDown:e];
}
- (void)selectAll:(id)sender { [self.editor selectGeometry:sender]; }
- (void)mouseDown:(NSEvent *)e {
    if (![self.window makeFirstResponder:self] || !_gl.program || _error) return;
    [self cancelDrag:nil];
    _start=_last=[self convertPoint:e.locationInWindow fromView:nil];
    if (e.buttonNumber==1) { _gesture=Gesture::Pan; return; }
    if (_pickingFocus) {
        _gesture=Gesture::Pick;
        _panOnDrag=(e.modifierFlags & NSEventModifierFlagShift)!=0;
        return;
    }
    const auto *obj=[self selection];
    _panOnDrag=(e.modifierFlags & NSEventModifierFlagShift)!=0;
    _extendPick=_panOnDrag || (e.modifierFlags & NSEventModifierFlagCommand);
    // Command always picks through the handles. Shift on a handle snaps.
    if (obj && !(e.modifierFlags & (NSEventModifierFlagOption|NSEventModifierFlagCommand))) {
        const auto g=[self project:*obj];
        studio::Point p{_start.x,_start.y};
        auto handle=g.hit(p);
        if (handle!=Grip::None) {
            _gesture=Gesture::Transform;
            _gl.drag.begin(g,handle,p,obj->model,[self selectionCenter]);
            [self refreshGizmo];
            return;
        }
    }
    if (e.modifierFlags & NSEventModifierFlagOption) {
        if (obj && obj->type!="vxPlane") _gesture=Gesture::Translate;
        else NSBeep();
    } else _gesture=Gesture::Pick;
}
- (void)selectAtStart {
    if (_measuring || !_gl.program || _error) return;
    auto p=[self convertPointToBacking:_start];
    [self.openGLContext makeCurrentContext];
    _gl.draw(self.drawable,false,true);
    unsigned char rgb[4]={};
    const auto x=int(std::floor(p.x)),y=int(std::floor(p.y));
    if (x>=_gl.x && y>=_gl.y && x<_gl.x+_gl.width && y<_gl.y+_gl.height)
        glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgb);
    NSInteger index=rgb[0]+256*rgb[1]+65536*rgb[2]-1;
    self.needsDisplay=YES;
    if (!_pickingFocus) {
        if (index>=0 || (!_extendPick && !_gl.solo)) [self.editor pick:index extending:_extendPick];
        return;
    }
    const auto *visible=index<0?nullptr:_gl.drawable(index);
    if (!visible || visible->type=="vxGrid") {
        _focusHint=visible?@"Grid bounds only    ·    Pick a surface    ·    Esc cancel":
                           @"No surface here    ·    Try again    ·    Esc cancel";
        [self refreshGizmo];
        return;
    }
    // The ID pass chooses a visible placement, including solo filtering. Recast
    // its pixel-centre ray using the source geometry, independent of GL depth.
    const Item item=*visible;
    const Camera view=_gl.camera;
    const double u=(x+.5-_gl.x)/_gl.width, v=(y+.5-_gl.y)/_gl.height;
    const auto ticket=++_focusTicket;
    _measuring=YES;
    [self refreshGizmo];
    if (!_focusQueue) _focusQueue=dispatch_queue_create("studio.focus",DISPATCH_QUEUE_SERIAL);
    __weak Viewport *weak=self;
    dispatch_async(_focusQueue,^{
        std::optional<Vec> hit;
        NSString *failure=nil;
        try { hit=focusHit(view,u,v,item); }
        catch(const std::exception &e) { failure=[NSString stringWithUTF8String:e.what()]; }
        dispatch_async(dispatch_get_main_queue(),^{
            Viewport *viewPort=weak;
            if (!viewPort || !viewPort.window || viewPort->_focusTicket!=ticket) return;
            viewPort->_measuring=NO;
            if (!hit) {
                viewPort->_focusHint=failure ?: @"No exact hit    ·    Try again    ·    Esc cancel";
                [viewPort refreshGizmo];
                return;
            }
            viewPort.pickingFocus=NO;
            [viewPort.editor focusOn:*hit node:index];
        });
    });
}
- (void)updateTransform:(NSPoint)p flags:(NSEventModifierFlags)flags {
    if (NSEqualPoints(_start,_last) && std::hypot(p.x-_start.x,p.y-_start.y)<2) return;
    _last=p;
    _gl.drag.update({p.x,p.y},flags & NSEventModifierFlagShift);
    _gl.dirty=true;
    self.needsDisplay=YES;
}
- (void)flagsChanged:(NSEvent *)e {
    if (_gesture==Gesture::Transform) [self updateTransform:_last flags:e.modifierFlags];
    else [super flagsChanged:e];
}
- (void)mouseDragged:(NSEvent *)e {
    const auto p=[self convertPoint:e.locationInWindow fromView:nil];
    if (_gesture==Gesture::Idle) return;
    if (_gesture==Gesture::Transform) {
        [self updateTransform:p flags:e.modifierFlags];
        return;
    }
    auto &c=_gl.camera;
    const double width=[self convertSizeFromBacking:NSMakeSize(_gl.width,1)].width;
    const double scale=2*c.tanX*c.distance/std::max(1.,width);
    const auto base=_gesture==Gesture::Translate?_start:_last;
    const double dx=p.x-base.x, dy=p.y-base.y;
    const auto offset=(c.right()*dx+c.right().cross(c.forward)*dy)*scale;
    if (_gesture==Gesture::Pick) {
        if (std::hypot(p.x-_start.x,p.y-_start.y)<3) return;
        _gesture=_panOnDrag?Gesture::Pan:Gesture::Orbit;
    }
    if (_gesture==Gesture::Pan) c.pivot=c.pivot-offset;
    else if (_gesture==Gesture::Translate) { _gl.delta=offset; _gl.dirty=true; }
    else if (_gesture==Gesture::Orbit) c.orbit(.006*dx,.006*dy);
    _last=p;
    self.needsDisplay=YES;
}
- (void)translateSelection:(Vec)delta {
    if (!(_gl.target() && delta.length()>0)) return;
    _gl.delta=delta;
    const auto changes=_gl.changes();
    _gl.delta={};
    _gl.dirty=true;
    [self.editor commitTransforms:changes tool:Tool::Move];
    self.needsDisplay=YES;
}
- (void)mouseUp:(NSEvent *)e {
    if (_gesture==Gesture::Transform) {
        [self updateTransform:[self convertPoint:e.locationInWindow fromView:nil] flags:e.modifierFlags];
        const auto &d=_gl.drag;
        const auto tool=d.gizmo.tool;
        const auto changes=d.initial.m!=d.preview.m ? _gl.changes() : PlacementEdits{};
        [self cancelDrag:nil];
        if (!changes.empty()) [self.editor commitTransforms:changes tool:tool];
        return;
    }
    if (_gesture==Gesture::Pick) [self selectAtStart];
    const auto delta=_gl.delta;
    _gl.delta={}; _gesture=Gesture::Idle;
    if (delta.length()>0) [self translateSelection:delta];
}
- (void)rightMouseDown:(NSEvent *)e { [self mouseDown:e]; }
- (void)rightMouseDragged:(NSEvent *)e { [self mouseDragged:e]; }
- (void)rightMouseUp:(NSEvent *)e { [self mouseUp:e]; }
- (void)scrollWheel:(NSEvent *)e {
    if (_gesture!=Gesture::Idle) return;
    const double speed=e.hasPreciseScrollingDeltas?.007:.11;
    _gl.camera.distance=std::clamp(_gl.camera.distance*std::exp(-e.scrollingDeltaY*speed),.001,1e6);
    self.needsDisplay=YES;
}
@end
