#include "IntentMemory.h"
#include <cmath>
#include <iostream>

using namespace studio::intent;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

int main() {
    try {
        Memory a,b;
        auto first=a.observe(2,true); // protect
        CHECK(first.updated && first.posterior.choice==1);
        for (int i=0;i<3;++i)
            CHECK(std::abs(first.single.probabilities[i]-first.posterior.probabilities[i])<1e-14);
        auto ambiguous=a.observe(3,true);
        CHECK(ambiguous.updated && ambiguous.single.choice==-1 && ambiguous.posterior.choice==1);
        CHECK(ambiguous.posterior.probabilities[1]<first.posterior.probabilities[1]);
        // An independent observer has no such history and stays uncertain.
        CHECK(b.observe(3,true).posterior.choice==-1);
        // Repeated observations of a goal must still admit a sudden change.
        for (int i=0;i<20;++i) a.observe(2,true);
        auto changed=a.observe(12,true);
        CHECK(changed.prior[2]>=refreshProbability/3. && changed.posterior.choice==2);
        CHECK(changed.posterior.probabilities[2]<changed.single.probabilities[2]);
        // Nothing heard is not evidence. An unsupported bin also only ages memory.
        auto sparse=a.observe(14,true);
        CHECK(!sparse.updated && sparse.posterior.probabilities==sparse.prior);
        auto missed=a.observe(0,false);
        CHECK(!missed.updated && missed.posterior.probabilities==missed.prior);
        CHECK(missed.prior[2]<sparse.prior[2]);
        for (int i=0;i<300;++i) missed=a.observe(0,false);
        CHECK(missed.posterior.choice<0);
        for (double p:missed.posterior.probabilities) CHECK(std::abs(p-1./3)<1e-12);
        auto kept=a.observe(12,false);
        CHECK(kept.updated && kept.posterior.choice<0);
        for (int bin:{-1,0,17}) {
            bool rejected=false;
            try { a.observe(bin,true); } catch (const std::invalid_argument &) { rejected=true; }
            CHECK(rejected);
        }
        std::cout<<"Separate histories, uncertain stops, reversals, sparse evidence and fading passed\n";
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
