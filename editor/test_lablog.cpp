#include "LabLog.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace studio;
namespace fs=std::filesystem;
namespace {

void check(bool ok,const char *why) { if (!ok) throw std::runtime_error(why); }
bool has(const std::string &s,const std::string &part) { return s.find(part)!=std::string::npos; }

std::vector<std::string> read(const LabLog &log) {
    std::ifstream in(log.path());
    std::vector<std::string> rows;
    for (std::string line;std::getline(in,line);) {
        check(!line.empty() && line.front()=='{' && line.back()=='}',"Expected one object per line");
        for (unsigned char c:line) check(c>=32,"Unescaped control byte");
        rows.push_back(line);
    }
    return rows;
}

void crowdRun(const fs::path &folder) {
    CrowdSettings settings{"Bronze \"Vénus\"\\\n",64,.14,1.4,.9,271828};
    LabLog log(folder,true);
    check(log.ok() && log.path().extension()==".jsonl","Creation failed");
    const auto observe=[&](CrowdPolicy policy, int tick) {
        CrowdSimulation a(settings),b(settings,policy);
        auto fa=a.evaluate(tick),fb=b.evaluate(tick);
        log.crowd(settings,policy,fa,a,fb,b,4,"seek");
    };
    observe(CrowdPolicy::Neural,29);
    observe(CrowdPolicy::Neural,0);
    observe(CrowdPolicy::Neural,29);
    auto rows=read(log);
    check(rows.size()==5 && has(rows[0],"\"version\":1") && has(rows[0],"\"hz\":120"),
          "Missing header or repeated recipe");
    check(has(rows[1],"Bronze \\\"Vénus\\\"\\\\\\u000a") && has(rows[1],"\"seed\":\"271828\""),
          "Missing recipe fields or incorrect escaping");
    check(rows[2]==rows[4] && has(rows[2],"\"reason\":\"yield\"") &&
          has(rows[2],"\"id\":4") && has(rows[2],"\"input\":[") &&
          has(rows[2],"\"requested\":[") && has(rows[2],"\"accepted\":["),
          "Incomplete or irreproducible decision");
    check(has(rows[3],"\"reason\":\"initial\"") && has(rows[3],"\"score\":null"),
          "Prediction at tick zero");
    observe(CrowdPolicy::NoHistory,29);
    settings.opposing=true;
    observe(CrowdPolicy::NoHistory,29);
    settings.mirror=true;
    observe(CrowdPolicy::NoHistory,29);
    log.note("bake","line\r\n\t\"quoted\"");
    rows=read(log);
    check(rows.size()==12 && has(rows[5],"\"revision\":2") && has(rows[7],"\"opposing\":true") &&
          has(rows[9],"\"mirror\":true") && has(rows[10],"\"revision\":4"),"Recipe revision mismatch");
    check(has(rows.back(),"line\\u000d\\u000a\\u0009\\\"quoted\\\""),"Invalid note escaping");
}

void particlesAndErrors(const fs::path &folder) {
    ParticleEmitter e;
    e.prototype="quartz";
    e.seed=~std::uint64_t(0);
    LabLog log(folder,false),other(folder,false);
    check(log.ok() && other.ok() && log.path()!=other.path(),"Session overwrite");
    log.particles(e,evaluateParticles(e,0),"start");
    e.intervalTicks=0;
    log.particles(e,evaluateParticles(e,0),"burst");
    const auto rows=read(log);
    check(rows.size()==5 && has(rows[1],"\"seed\":\"18446744073709551615\"") &&
          has(rows[2],"\"emitted\":1,") && has(rows[3],"\"interval_ticks\":0") &&
          has(rows[4],"\"in_flight\":96"),"Missing particle state");
    LabLog blocked(log.path(),true);
    check(!blocked.ok(),"Treated file as directory");
    blocked.note("start","should not overwrite");
    log.note("oversize",std::string(32769,'x'));
    check(!log.ok() && read(log)==rows,"Failed record damaged earlier events");
}

} // namespace

int main() {
    auto folder=fs::temp_directory_path()/("vxr-lab-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    check(fs::create_directory(folder),"Could not create unique scratch folder");
    crowdRun(folder/"nested");
    particlesAndErrors(folder);
    fs::remove_all(folder);
    std::cout<<"Lab session logging tests passed.\n";
}
