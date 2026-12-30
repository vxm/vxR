#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace studio::yieldnet {

using Features=std::array<double,18>;

namespace detail {

// Rows are laid out as input coefficients followed by one bias.
struct Layer {
    std::size_t offset,inputs,outputs;
    constexpr std::size_t row(std::size_t j) const { return offset+j*(inputs+1); }
    constexpr std::size_t end() const { return row(outputs); }
};
inline constexpr Layer body{0,2,3}, surroundings{body.end(),12,8}, history{surroundings.end(),4,4};
inline constexpr Layer joint{history.end(),15,8}, head{joint.end(),8,1};
static_assert(body.inputs+surroundings.inputs+history.inputs==Features{}.size());
static_assert(body.outputs+surroundings.outputs+history.outputs==joint.inputs);
static_assert(joint.outputs==head.inputs);
} // namespace detail

struct Weights {
    std::array<double,detail::head.end()> values{};
};

namespace detail {
struct Activations {
    std::array<double,joint.inputs> encoded;
    std::array<double,joint.outputs> hidden;
};

inline double dot(const double *row,const double *x,std::size_t inputs) {
    double result=row[inputs];
    for (std::size_t i=0;i<inputs;++i) result+=row[i]*x[i];
    return result;
}

// Both the trainer and the lab evaluate exactly the same model. Check
// pre-activations so that tanh cannot hide an infinite input or weight.
inline double forward(const Weights &w,const Features &x,Activations &a) {
    auto layer=[&](Layer l,const double *in,double *out) {
        for (std::size_t j=0;j<l.outputs;++j) {
            const double v=dot(w.values.data()+l.row(j),in,l.inputs);
            if (!std::isfinite(v)) return false;
            out[j]=std::tanh(v);
        }
        return true;
    };
    if (!layer(body,x.data(),a.encoded.data()) ||
        !layer(surroundings,x.data()+body.inputs,a.encoded.data()+body.outputs) ||
        !layer(history,x.data()+body.inputs+surroundings.inputs,a.encoded.data()+body.outputs+surroundings.outputs) ||
        !layer(joint,a.encoded.data(),a.hidden.data())) return std::numeric_limits<double>::quiet_NaN();
    const double z=dot(w.values.data()+head.offset,a.hidden.data(),head.inputs);
    if (!std::isfinite(z)) return std::numeric_limits<double>::quiet_NaN();
    const double e=std::exp(-std::abs(z));
    return (z>=0 ? 1. : e)/(1.+e);
}
} // namespace detail

// A nonfinite result signals the caller to retain baseline steering.
inline double predict(const Weights &w,const Features &x) {
    detail::Activations a;
    return detail::forward(w,x,a);
}

} // namespace studio::yieldnet
