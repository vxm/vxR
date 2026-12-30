#pragma once

// Offline only. The editor uses YieldNetwork.h and the frozen weights.
#include "YieldNetwork.h"
#include <algorithm>
#include <cstdint>
#include <numeric>
#include <random>
#include <stdexcept>
#include <vector>

namespace studio::yieldnet {

struct Example {
    Features input;
    double target;
};

namespace detail {
inline Weights initialize(std::mt19937_64 &rng) {
    Weights w;
    for (Layer l:{body,surroundings,history,joint,head}) {
        // Xavier uniform. Leave biases at zero and map exactly 53 random
        // bits per coefficient so the draw order is independent of the STL.
        const double scale=std::sqrt(6./(l.inputs+l.outputs));
        for (std::size_t j=0;j<l.outputs;++j)
            for (std::size_t i=0;i<l.inputs;++i)
                w.values[l.row(j)+i]=(double(rng()>>11)*0x1p-52-1.)*scale;
    }
    return w;
}

inline void addGradient(const Weights &w,const Example &sample,Weights &gradient) {
    Activations a;
    const double p=forward(w,sample.input,a);
    if (!std::isfinite(p)) throw std::invalid_argument("Nonfinite yield network activation.");
    auto row=[&](Layer l,std::size_t j,const double *x,double delta,double *upstream) {
        const auto base=l.row(j);
        for (std::size_t i=0;i<l.inputs;++i) {
            gradient.values[base+i]+=x[i]*delta;
            if (upstream) upstream[i]+=w.values[base+i]*delta;
        }
        gradient.values[base+l.inputs]+=delta;
    };

    // d(binary cross-entropy)/d(logit) cancels the sigmoid derivative.
    std::array<double,joint.outputs> hiddenGrad{};
    std::array<double,joint.inputs> encodedGrad{};
    row(head,0,a.hidden.data(),p-sample.target,hiddenGrad.data());
    for (std::size_t j=0;j<joint.outputs;++j) {
        const double v=a.hidden[j];
        row(joint,j,a.encoded.data(),hiddenGrad[j]*(1-v*v),encodedGrad.data());
    }
    std::size_t start=0,k=0;
    for (Layer l:{body,surroundings,history}) {
        for (std::size_t j=0;j<l.outputs;++j,++k) {
            const double v=a.encoded[k];
            row(l,j,sample.input.data()+start,encodedGrad[k]*(1-v*v),nullptr);
        }
        start+=l.inputs;
    }
}

// Fisher-Yates with rejection to remove modulo bias. std::shuffle can
// produce different permutations for the same seed across C++ libraries.
inline void shuffle(std::mt19937_64 &rng,std::vector<std::size_t> &order) {
    for (std::uint64_t n=order.size();n>1;--n) {
        const auto threshold=(0-n)%n;
        auto r=rng();
        while (r<threshold) r=rng();
        std::swap(order[n-1],order[r%n]);
    }
}
} // namespace detail

inline Weights fit(const std::vector<Example> &examples,std::uint64_t seed,int epochs) {
    if (examples.empty() || epochs<=0) throw std::invalid_argument("Yield training needs data and positive epochs.");
    for (const auto &s:examples) {
        if (!(s.target>=0 && s.target<=1)) throw std::invalid_argument("Invalid yield target.");
        for (double v:s.input) if (!std::isfinite(v)) throw std::invalid_argument("Nonfinite yield feature.");
    }
    constexpr std::size_t batch=64;
    constexpr double beta1=.9,beta2=.999,rate=.003,epsilon=1e-8;
    std::mt19937_64 rng(seed);
    Weights w=detail::initialize(rng),first,second;
    double power1=1,power2=1;
    std::vector<std::size_t> order(examples.size());
    std::iota(order.begin(),order.end(),std::size_t{0});
    for (int epoch=0;epoch<epochs;++epoch) {
        detail::shuffle(rng,order);
        for (std::size_t start=0;start<order.size();start+=batch) {
            const std::size_t count=std::min(batch,order.size()-start);
            Weights gradient;
            for (std::size_t i=0;i<count;++i)
                detail::addGradient(w,examples[order[start+i]],gradient);
            power1*=beta1; power2*=beta2;
            for (std::size_t j=0;j<w.values.size();++j) {
                const double g=gradient.values[j]/count;
                double &m=first.values[j],&v=second.values[j];
                m=beta1*m+(1-beta1)*g;
                v=beta2*v+(1-beta2)*g*g;
                if (!std::isfinite(v)) throw std::overflow_error("Nonfinite Adam second moment.");
                w.values[j]-=rate*(m/(1-power1))/(std::sqrt(v/(1-power2))+epsilon);
            }
        }
    }
    return w;
}

} // namespace studio::yieldnet
