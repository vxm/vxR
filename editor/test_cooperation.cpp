#include "CrowdSimulation.h"
#include <stdexcept>
using namespace studio;
static void check(bool ok) { if (!ok) throw std::runtime_error("Cooperation regression"); }

int main() {
    CrowdSettings s{"Lab",64,.14,1.4,1.05,271828,true};
    CrowdSimulation rules(s),model(s,CrowdPolicy::Cooperative);
    auto t0=rules.evaluate(120);
    auto decisions=rules.offers();
    check(rules.metrics().yields==0 && !decisions.empty());
    auto unchanged=rules.evaluate(120);
    for (std::size_t i=0;i<s.count;++i)
        check((t0.instances[i].position-unchanged.instances[i].position).length()==0);
    for (auto &o:decisions) {
        check(o.tick==121 && o.actor && o.score>=0 && o.score<=1);
        if (o.useful()) check(o.actor!=o.other && o.before-o.after==o.gain && o.gain>=3 && o.net>0);
    }
    auto fromModel=model.evaluate(600);
    std::vector<int> plan;
    for (auto &c:model.choices()) plan.push_back(int(c.selected.actor));
    check(plan.size()==offerCount && plan[4]);
    const auto offer=model.choices()[4].selected;
    check(offer.useful());
    CrowdSimulation planned(s,CrowdPolicy::Planned,plan);
    auto replay=planned.evaluate(600);
    for (std::size_t i=0;i<s.count;++i)
        check((fromModel.instances[i].position-replay.instances[i].position).length()==0);

    // Replay just this decision from scratch. Measure the two clearance
    // events and the entire group's time, independently of offers().
    std::vector<int> single(offerCount);
    single[4]=int(offer.actor);
    CrowdSimulation one(s,CrowdPolicy::Planned,single);
    int a=0,b=0;
    for (int t=121;t<=120+benefitTicks;++t) {
        const auto left=rules.evaluate(t),right=one.evaluate(t);
        if (!a && s.direction(offer.other)*left.instances[offer.other-1].position.x>=s.radius) a=t-120;
        if (!b && s.direction(offer.other)*right.instances[offer.other-1].position.x>=s.radius) b=t-120;
    }
    check(a==offer.before && b==offer.after && a-b==offer.gain);
    check(int(rules.metrics().approachSteps)-int(one.metrics().approachSteps)==offer.net);
    check(one.metrics().yields>0 && one.metrics().yields<=brakeTicks);
    bool rejected=false;
    try {
        single[0]=1; CrowdSimulation invalid(s,CrowdPolicy::Planned,single);
        invalid.evaluate(1);
    } catch (const std::invalid_argument &) { rejected=true; }
    check(rejected);
    check(planned.evaluate(0).tick==0 && planned.choices().empty());
    planned.evaluate(121);
    check(planned.choices().back().selected.actor==offer.actor);
}
