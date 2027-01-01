#include "LabLog.h"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace studio {
namespace {

constexpr std::size_t maxBytes=64*1024*1024;

std::ostringstream record() {
    std::ostringstream out;
    out.exceptions(std::ios::badbit|std::ios::failbit);
    out.imbue(std::locale::classic());
    out<<std::setprecision(std::numeric_limits<double>::max_digits10)<<std::boolalpha;
    return out;
}

// The UI supplies UTF-8. Keep notes as strings even if they look like JSON.
std::string quote(const std::string &value) {
    if (value.size()>32768) throw std::length_error("Oversize lab log field");
    constexpr char hex[]="0123456789abcdef";
    std::string result="\"";
    for (unsigned char c:value) {
        if (c<32) {
            result+="\\u00";
            result+=hex[c>>4];
            result+=hex[c&15];
        } else {
            if (c=='"' || c=='\\') result+='\\';
            result+=char(c);
        }
    }
    return result+'"';
}

std::ostream &operator<<(std::ostream &out,Vec v) {
    return out<<'['<<v.x<<','<<v.y<<','<<v.z<<']';
}

void trial(std::ostream &out,const InstanceSnapshot &frame,const CrowdSimulation &sim,
           CrowdPolicy policy,std::size_t selected) {
    const auto &m=sim.metrics();
    const auto &decisions=sim.decisions();
    out<<"{\"through\":"<<m.through<<",\"right\":"<<m.right<<",\"left\":"<<m.left
       <<",\"approach_steps\":"<<m.approachSteps
       <<",\"corrected_steps\":"<<m.corrections<<",\"yield_steps\":"<<m.yields
       <<",\"fallbacks\":"<<m.fallbacks<<",\"wait_s\":"<<m.waitSeconds
       <<",\"worst_wait_s\":"<<m.worstWait<<",\"correction\":"<<m.correctionDistance
       <<",\"braking\":"<<m.brakeDistance;
    if (selected && selected<=decisions.size() && selected<=frame.instances.size()) {
        const auto &d=decisions[selected-1];
        const auto &agent=frame.instances[selected-1];
        const char *reason=!frame.tick?"initial":!d.eligible?"cleared":d.fallback?"fallback":
            policy==CrowdPolicy::Rules?"rules":d.brake>0?"yield":"keep_speed";
        out<<",\"decision\":{\"id\":"<<agent.id<<",\"reason\":\""<<reason
           <<"\",\"position\":"<<agent.position<<",\"score\":";
        if (d.eligible && !d.fallback &&
            (policy==CrowdPolicy::Neural || policy==CrowdPolicy::NoHistory) && std::isfinite(d.probability))
            out<<d.probability;
        else out<<"null";
        out<<",\"brake\":"<<d.brake<<",\"desired\":"<<d.desired<<",\"requested\":"<<d.requested
           <<",\"accepted\":"<<d.accepted<<",\"forced_loss\":"<<d.forcedLoss;
        if (d.eligible) {
            out<<",\"input\":[";
            for (std::size_t i=0;i<d.input.size();++i) {
                if (i) out<<',';
                if (std::isfinite(d.input[i])) out<<d.input[i];
                else out<<"null";
            }
            out<<']';
        }
        out<<'}';
    }
    out<<'}';
}
} // namespace

LabLog::LabLog(const std::filesystem::path &folder,bool crowd) noexcept {
    try {
        std::filesystem::create_directories(folder);
        const auto now=std::chrono::system_clock::now().time_since_epoch();
        const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
        const std::string lab=crowd?"crowd":"particles";
        const auto stem=lab+"-"+std::to_string(ms)+"-";
        for (int n=0;n<128;++n) {
            path_=folder/(stem+std::to_string(n)+".jsonl");
            file_=std::fopen(path_.string().c_str(),"wbx");
            if (file_ || errno!=EEXIST) break;
        }
        if (!file_) { path_.clear(); return; }
        write("{\"type\":\"session\",\"version\":1,\"lab\":\""+lab+"\",\"start_ms\":"+
              std::to_string(ms)+",\"hz\":"+std::to_string(simulationHz)+
              ",\"unitsPerSecond\":"+std::to_string(SimulationClock::perSecond)+
              ",\"precision\":\"binary64\",\"motion_units\":\"displacement_per_tick\"}");
    } catch (...) { close(); }
}

LabLog::~LabLog() { close(); }

void LabLog::close() noexcept {
    if (file_) std::fclose(file_);
    file_=nullptr;
}

void LabLog::write(const std::string &line) noexcept {
    if (!file_) return;
    if (line.size()+1>maxBytes-bytes_) { close(); return; }
    if (std::fwrite(line.data(),1,line.size(),file_)!=line.size() ||
        std::fputc('\n',file_)==EOF || std::fflush(file_)!=0) { close(); return; }
    bytes_+=line.size()+1;
}

void LabLog::recipe(std::string fields) {
    if (fields==recipe_) return;
    loggedChoices_=0;
    recipe_=std::move(fields);
    write("{\"type\":\"recipe\",\"revision\":"+std::to_string(++revision_)+","+recipe_+"}");
}

void LabLog::crowd(const CrowdSettings &s,CrowdPolicy policy,
                   const InstanceSnapshot &aFrame,const CrowdSimulation &a,
                   const InstanceSnapshot &bFrame,const CrowdSimulation &b,
                   std::size_t selected,const std::string &event,const std::string &planLog) noexcept {
    if (!file_) return;
    try {
        auto r=record();
        r<<"\"prototype\":"<<quote(s.prototype)<<",\"seed\":\""<<s.seed<<"\",\"count\":"<<s.count
         <<",\"radius\":"<<s.radius<<",\"speed\":"<<s.speed<<",\"gap\":"<<s.gap
         <<",\"opposing\":"<<s.opposing<<",\"mirror\":"<<s.mirror
         <<",\"policy_a\":"<<int(CrowdPolicy::Rules)
         <<",\"policy_b\":"<<int(policy)<<",\"plan_log\":"<<quote(planLog);
        recipe(r.str());
        // A redraw can skip multiple planning ticks. Record their evidence
        // before the displayed frame, including the decision to abstain.
        const auto &choices=b.choices();
        loggedChoices_=std::min(loggedChoices_,choices.size());
        for (;loggedChoices_<choices.size();++loggedChoices_) {
            const auto &c=choices[loggedChoices_];
            const auto &o=c.selected;
            auto entry=record();
            entry<<"{\"type\":\"choice\",\"revision\":"<<revision_<<",\"tick\":"<<c.tick
                 <<",\"timeUnits\":"<<SimulationClock::ticks(c.tick)
                 <<",\"considered\":"<<c.considered<<",\"qualified\":"<<c.qualified
                 <<",\"reason\":\""<<(!c.qualified?"no_verified_gain":!o.actor?"plan_declined":
                     policy==CrowdPolicy::Planned?"plan_verified":"ranked_verified")<<'"';
            if (o.actor) {
                entry<<",\"actor\":"<<o.actor<<",\"other\":"<<o.other<<",\"score\":"<<o.score
                     <<",\"gain_ticks\":"<<o.gain<<",\"cost_ticks\":"<<o.cost
                     <<",\"net_person_ticks\":"<<o.net<<",\"helped\":"<<o.helped<<",\"hurt\":"<<o.hurt
                     <<",\"censored\":"<<o.censored<<",\"window_ticks\":"<<benefitTicks
                     <<",\"clear_without\":"<<o.before<<",\"clear_with\":"<<o.after<<",\"features\":[";
                for (std::size_t i=0;i<o.input.size();++i) entry<<(i?",":"")<<o.input[i];
                entry<<']';
            }
            entry<<'}';
            write(entry.str());
        }
        auto out=record();
        out<<"{\"type\":\"frame\",\"revision\":"<<revision_<<",\"tick\":"<<aFrame.tick
           <<",\"timeUnits\":"<<SimulationClock::ticks(aFrame.tick)
           <<",\"event\":"<<quote(event)<<",\"selected\":"<<selected<<",\"a\":";
        trial(out,aFrame,a,CrowdPolicy::Rules,selected);
        out<<",\"b\":";
        trial(out,bFrame,b,policy,selected);
        out<<'}';
        write(out.str());
    } catch (...) { close(); }
}

void LabLog::particles(const ParticleEmitter &e,const InstanceSnapshot &frame,
                       const std::string &event) noexcept {
    if (!file_) return;
    try {
        auto r=record();
        r<<"\"prototype\":"<<quote(e.prototype)<<",\"seed\":\""<<e.seed<<"\",\"count\":"<<e.count
         <<",\"origin\":"<<e.origin<<",\"velocity\":"<<e.velocity<<",\"spread\":"<<e.spread
         <<",\"interval_ticks\":"<<e.intervalTicks<<",\"radius\":"<<e.radius
         <<",\"gravity\":"<<e.gravity<<",\"restitution\":"<<e.restitution;
        recipe(r.str());
        const auto &batch=frame.instances;
        const auto grounded=std::count_if(batch.begin(),batch.end(),[](const auto &p){return p.grounded;});
        auto out=record();
        out<<"{\"type\":\"frame\",\"revision\":"<<revision_<<",\"tick\":"<<frame.tick
           <<",\"timeUnits\":"<<SimulationClock::ticks(frame.tick)
           <<",\"event\":"<<quote(event)<<",\"emitted\":"<<batch.size()
           <<",\"grounded\":"<<grounded<<",\"in_flight\":"<<batch.size()-grounded<<'}';
        write(out.str());
    } catch (...) { close(); }
}

void LabLog::note(const std::string &event,const std::string &detail) noexcept {
    if (!file_) return;
    try {
        write("{\"type\":\"note\",\"revision\":"+std::to_string(revision_)+
              ",\"event\":"+quote(event)+",\"detail\":"+quote(detail)+"}");
    } catch (...) { close(); }
}

} // namespace studio
