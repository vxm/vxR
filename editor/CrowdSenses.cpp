#include "CrowdSenses.h"

#include <algorithm>
#include <array>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace studio {
namespace {
constexpr int width=CrowdSenses::width,height=CrowdSenses::height;
constexpr double eye=7.2; // Dimensions of the diagnostic mannequins in footprint radii.
constexpr Vec gold{.86,.33,.052},blue{.045,.30,.83},ink{.052,.074,.11};
struct Walker {
    Vec foot,lean;
    bool incoming;
};

struct Hit {
    double t;
    Vec color;
};

// Eye space has +X forward, +Y up and +Z to the right. The ray parameter
// is forward depth. An affine shear tilts the jacket towards the last motion.
void person(Hit &hit,const Walker &w,Vec ray) {
    const Vec coat=w.incoming?blue:gold;
    const auto head=w.foot+Vec{0,eye,0}+w.lean;
    auto shade=[&](double t,Vec n,Vec base) {
        const double light=.43+.48*std::max(0.,.8*n.y-.6*n.x)+.21*std::max(0.,n.y);
        hit={t,base*light};
    };
    const double a=ray.dot(ray),b=head.dot(ray),r=.55;
    const double disc=b*b-a*(head.dot(head)-r*r);
    if (disc>0) {
        const double t=(b-std::sqrt(disc))/a;
        if (t>0 && t<hit.t) {
            const Vec n=(ray*t-head)*(1./r);
            const bool visor=w.incoming && n.x<-.32 && n.y>-.20 && n.y<.24;
            shade(t,n,visor?ink:(coat*.66+Vec{.22,.20,.18}));
        }
    }
    auto cylinder=[&](Vec base,Vec slope,double length,double radius,bool jacket) {
        const Vec origin=base-slope*base.y,d=ray-slope*ray.y;
        const double u=d.x*d.x+d.z*d.z,v=d.x*origin.x+d.z*origin.z;
        const double discriminant=v*v-u*(origin.x*origin.x+origin.z*origin.z-radius*radius);
        if (discriminant<0 || u<1e-12) return;
        const double t=(v-std::sqrt(discriminant))/u;
        const double y=t*ray.y-base.y;
        if (t>0 && t<hit.t && y>=0 && y<=length) {
            Vec n={d.x*t-origin.x,0,d.z*t-origin.z};
            n.y=-n.dot(slope);
            const Vec material=jacket?(y>2.83 && y<3.04?Vec{.8,.78,.67}:coat):ink;
            shade(t,n.unit({0,1,0}),material);
        }
        // The eye is higher than both caps.
        if (ray.y>=0) return;
        const double cap=(base.y+length)/ray.y;
        if (cap>0 && cap<hit.t) {
            const Vec delta=d*cap-origin;
            if (delta.x*delta.x+delta.z*delta.z<=radius*radius)
                shade(cap,{0,1,0},jacket?coat:ink);
        }
    };
    cylinder(w.foot+Vec{0,3.,0},w.lean*(1/3.7),3.7,.78,true);
    for (double side:{-.35,.35}) cylinder(w.foot+Vec{0,0,side},{},3.,.25,false);
}

unsigned char channel(double linear) {
    const double v=std::clamp(linear,0.,1.);
    return static_cast<unsigned char>(std::lround(255.*(v<.0031308?12.92*v:1.055*std::pow(v,1./2.4)-.055)));
}

void view(CrowdSenses &result,const std::vector<Walker> &people,double wall,double center,double edge) {
    result.rgb.resize(width*height*3);
    constexpr double lens=85.;
    constexpr Vec haze{.73,.82,.88};
    for (int x=0;x<width;++x) {
        const double z=(x+.5-width*.5)/lens;
        const double jamb=std::abs(z*wall-center)-edge;
        const bool wallHit=wall>0 && jamb>=0;
        const double limit=wallHit?wall:1e6;
        // The silhouette fits within the collision footprint. Cull once
        // per vertical ray fan instead of allocating a full depth buffer.
        std::array<const Walker*,64> visible{};
        std::size_t count=0;
        for (const auto &w:people) {
            auto p=w.foot;
            if (p.x+1<=0 || p.x-1>limit) continue;
            const double cross=p.z-z*p.x;
            if (cross*cross<=1+z*z) visible[count++]=&w;
        }
        for (int y=0;y<height;++y) {
            const Vec ray={1,(height*.36-y-.5)/lens,z};
            Hit hit{limit,haze};
            if (wallHit) {
                const double h=eye+wall*ray.y;
                const double panel=std::abs(std::remainder(jamb,5.));
                const double weight=(panel<.055?.64:1.)*std::clamp(.74+h*.033,.47,1.12);
                hit.color=(jamb<.23?ink:Vec{.42,.45,.46})*weight;
                if (h<.47) hit.color=ink;
            }
            const double floor=ray.y<0?-eye/ray.y:1e6;
            if (floor<limit) {
                const double side=z*floor;
                double light=1.;
                // A broad contact shadow under each proxy, with a wall test
                // so a hidden agent cannot paint through solid concrete.
                for (const auto &w:people) {
                    const double dx=w.foot.x-floor,dz=w.foot.z-side;
                    const double d2=dx*dx+dz*dz;
                    if (d2>5.) continue;
                    if ((wall-floor)*(wall-w.foot.x)<0 &&
                        std::abs(side+dz*(wall-floor)/dx-center)>=edge) continue;
                    light=std::min(light,.33+.134*d2);
                }
                if (std::abs(std::remainder(floor-wall,4.))<.036 ||
                    std::abs(std::remainder(side-center,4.))<.036) light*=.7;
                hit={floor,Vec{.34,.33,.30}*light};
            }
            for (std::size_t j=0;j<count;++j) person(hit,*visible[j],ray);
            const double transmission=std::exp(-.009*hit.t);
            const Vec rgb=hit.color*transmission+haze*(1.-transmission);
            auto dst=result.rgb.data()+3*(y*width+x);
            dst[0]=channel(rgb.x); dst[1]=channel(rgb.y); dst[2]=channel(rgb.z);
        }
    }
}
} // namespace

CrowdSenses senseCrowd(const CrowdSettings &s,const InstanceSnapshot &frame,std::size_t id) {
    if (!id || id>frame.instances.size() || frame.instances.size()!=s.count || s.count>64 ||
        !(s.radius>=.1 && s.radius<=.18 && s.speed>=.7 && s.speed<=2.2 && s.gap>=.9 && s.gap<=3.4))
        throw std::invalid_argument("Invalid doorway or listener.");
    const auto &me=frame.instances[id-1];
    const double dir=s.direction(id);
    const auto wall=-me.position.x*dir,center=-me.position.z*dir,edge=s.gap*.5;
    CrowdSenses result;
    std::vector<Walker> people;
    for (std::size_t i=0;i<s.count;++i) {
        const auto &p=frame.instances[i];
        if (p.id!=i+1 || !std::isfinite(p.position.length()) || !std::isfinite(p.velocity.length()))
            throw std::invalid_argument("Invalid crowd snapshot.");
        if (p.id==id) continue;
        const double x=dir*(p.position.x-me.position.x),z=dir*(p.position.z-me.position.z);
        const auto speed=std::clamp(std::hypot(p.velocity.x,p.velocity.z)/s.speed,0.,1.);
        const auto lean=Vec{p.velocity.x,0,p.velocity.z}.unit({})*(dir*.19*speed);
        people.push_back({{x/s.radius,-eye,z/s.radius},lean,s.direction(p.id)!=dir});
        if (speed==0) continue;

        // Intensity falls with squared distance from floor to ear. A blocked
        // path bends around the nearest jamb, arrives there in azimuth and
        // loses high frequencies. This is a cue model, not calibrated SPL.
        double range=std::hypot(x,z),pan=range>0?z/range:0.,transmission=1.;
        if (wall*(wall-x)<0 && std::abs(z*wall/x-center)>edge) {
            const double jamb=center+std::copysign(edge,z*wall/x-center);
            const auto toEar=std::hypot(wall,jamb);
            const auto via=toEar+std::hypot(x-wall,z-jamb);
            transmission=.14/(1.+12.*std::max(0.,via-range));
            range=via;
            pan=jamb/toEar;
        }
        const auto distance=std::hypot(range,eye*s.radius);
        const double power=transmission*speed*speed/(distance*distance);
        const double l=power*(1.-.72*pan),r=power*(1.+.72*pan);
        result.left+=l; result.right+=r;
        result.sounds.push_back({l,r,pan,speed,transmission,distance,
                                p.id*0x9e3779b97f4a7c15ULL+std::uint64_t(frame.tick)});
    }
    view(result,people,wall/s.radius,center/s.radius,edge/s.radius);
    return result;
}

std::string CrowdSenses::summary() const {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<"Footstep energy L "<<std::fixed<<std::setprecision(3)<<left<<" R "<<right<<". ";
    if (left+right==0) out<<"Quiet.";
    else if (left>1.16*right) out<<"Stronger on the left.";
    else if (right>1.16*left) out<<"Stronger on the right.";
    else out<<"Balanced across both ears.";
    return out.str();
}

std::vector<std::int16_t> CrowdSenses::stereo(int milliseconds) const {
    if (milliseconds<1 || milliseconds>2000) throw std::invalid_argument("Choose 1 to 2000 ms of audio.");
    const auto frames=milliseconds*sampleRate/1000;
    std::vector<double> mix(2*frames);
    for (const auto &s:sounds) {
        auto seed=s.seed;
        auto noise=[&](){
            seed^=seed>>12; seed^=seed<<25; seed^=seed>>27;
            return 2.*double((seed*2685821657736338717ULL)>>11)*0x1p-53-1.;
        };
        const int period=int(sampleRate/(.8+1.4*s.speed));
        const int delay=int(std::lround(8.*s.pan));
        const int onset=12+int(sampleRate*(.075*(noise()+1.)+s.distance/343.));
        const double gain[]={std::sqrt(s.left),std::sqrt(s.right)};
        for (int start=onset;start<frames;start+=period) {
            double low=0,high=0;
            for (int k=0;k<sampleRate/5 && start+k<frames;++k) {
                const double t=double(k)/sampleRate;
                const double n=noise();
                low+=.024*(n-low);
                high+=(.06+.35*s.transmission)*(n-high);
                const double pulse=(1.-std::exp(-1200.*t))*
                    (3.*low*std::exp(-31.*t)+high*std::exp(-75.*t));
                for (int ch=0;ch<2;++ch) {
                    const int index=start+k+(ch?-delay:delay);
                    if (index<frames) mix[2*index+ch]+=gain[ch]*pulse;
                }
            }
        }
    }
    std::vector<std::int16_t> out(mix.size());
    for (std::size_t i=0;i<out.size();++i) out[i]=std::int16_t(std::lround(10000.*std::tanh(.49*mix[i])));
    return out;
}
} // namespace studio
