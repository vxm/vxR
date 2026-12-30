#include "YieldTrainer.h"
#include <iostream>

using namespace studio::yieldnet;
namespace {
void check(bool ok,const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

void gradients() {
    std::mt19937_64 rng(271828);
    auto w=detail::initialize(rng);
    Example sample{{},.3};
    for (std::size_t i=0;i<sample.input.size();++i) sample.input[i]=std::sin(double(i)+.75);
    auto loss=[&] {
        const double p=predict(w,sample.input);
        return -sample.target*std::log(p)-(1-sample.target)*std::log1p(-p);
    };
    Weights g;
    detail::addGradient(w,sample,g);
    constexpr double h=1.e-5;
    for (std::size_t i=0;i<w.values.size();++i) {
        auto &v=w.values[i];
        const double old=v;
        v=old+h; const double plus=loss();
        v=old-h; const double minus=loss();
        v=old;
        check(std::abs((plus-minus)/(2*h)-g.values[i])<1.e-8,"Incorrect yield network gradient.");
    }
}

void learn() {
    // All three encoders need to contribute to separate these eight cases.
    std::vector<Example> examples;
    for (int i=0;i<513;++i) {
        Example s{};
        s.input[0]=(i&1)?1:-1;
        s.input[9]=(i&2)?1:-1;
        s.input[17]=(i&4)?1:-1;
        s.target=s.input[0]+s.input[9]+s.input[17]>0;
        examples.push_back(s);
    }
    auto w=fit(examples,4201,20);
    check(w.values==fit(examples,4201,20).values,"Repeat training differed.");
    check(w.values!=fit(examples,4202,20).values,"Training seed ignored.");
    for (auto &s:examples)
        check(std::abs(predict(w,s.input)-s.target)<.08,"Did not learn all three input groups.");
}

void invalid() {
    auto reject=[](const std::vector<Example> &examples,int epochs=1) {
        try { fit(examples,4,epochs); }
        catch (const std::invalid_argument &) { return; }
        throw std::runtime_error("Accepted invalid training data.");
    };
    const double inf=std::numeric_limits<double>::infinity();
    reject({});
    reject({Example{}},0);
    reject({Example{{},1.01}});
    reject({Example{{},std::numeric_limits<double>::quiet_NaN()}});
    reject({Example{{inf},0}});
    Weights w;
    check(predict(w,{})==.5,"Zero weights must give a neutral probability.");
    w.values.back()=1000;
    check(predict(w,{})==1,"Unstable positive sigmoid.");
    w.values.back()=-1000;
    check(predict(w,{})==0,"Unstable negative sigmoid.");
    w.values[0]=inf;
    check(std::isnan(predict(w,{})),"Invalid weights must signal fallback.");
    check(std::isnan(predict({},Features{inf})),"Invalid input must signal fallback.");
}
} // namespace

int main() {
    gradients();
    learn();
    invalid();
    std::cout<<"Yield network gradients and training passed.\n";
}
