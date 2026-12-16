#include "Color.h"
#include "MathUtils.h"

using namespace vxCore;

// http://hyperphysics.phy-astr.gsu.edu/hbase/vision/cie.html#c4

scalar mxc = 220.0 / 256.0;
scalar mnc = 10.0 / 256.0;

Color::Color(const scalar r, const scalar g, const scalar b, const scalar alpha)
	: m_r(r), m_g(g), m_b(b), m_a(alpha)
{
}

Color::Color(const v3s &other) : m_r(other.x()), m_g(other.y()), m_b(other.z())
{
}

Color::Color(scalar other) : m_r(other), m_g(other), m_b(other) {}

Color &Color::operator=(const v3s &otro)
{
	set(otro.x(), otro.y(), otro.z());
	return *this;
}

Color Color::lookup(const Color &col) { return MU::remap(col, mnc, mxc); }

Color Color::lookup(const scalar r, const scalar g, const scalar b,
					const scalar a)
{
	return {MU::remap(r, mnc, mxc), MU::remap(g, mnc, mxc),
			MU::remap(b, mnc, mxc), MU::remap(a, mnc, mxc)};
}

Color Color::lookup256(const int r, const int g, const int b, const int a)
{
	return {MU::remap(r / scalar(255.0), mnc, mxc),
			MU::remap(g / scalar(255.0), mnc, mxc),
			MU::remap(b / scalar(255.0), mnc, mxc),
			MU::remap(a / scalar(255.0), mnc, mxc)};
}

Color Color::lookup256(const Color &col)
{
	return MU::remap(col / scalar(255.0), mnc, mxc);
}

Color Color::indexColor(const unsigned char idx)
{
	// Brick colors. The low seven bits of a voxel are the index; bit 7 is
	// the active flag, so callers mask it off before asking.
	switch (idx % 25)
	{
	case 0:
		return Color(0.72, 0.16, 0.12, 1.0);
	case 1:
		return Color(0.16, 0.52, 0.22, 1.0);
	case 2:
		return Color(0.14, 0.28, 0.72, 1.0);
	case 3:
		return Color(0.86, 0.72, 0.16, 1.0);
	case 4:
		return Color(0.90, 0.52, 0.12, 1.0);
	case 5:
		return Color(0.55, 0.55, 0.52, 1.0);
	case 6:
		return Color(0.22, 0.22, 0.24, 1.0);
	case 7:
		return Color(0.10, 0.42, 0.28, 1.0);
	case 8:
		return Color(0.55, 0.12, 0.16, 1.0);
	case 9:
		return Color(0.20, 0.45, 0.72, 1.0);
	case 10:
		return Color(0.78, 0.62, 0.28, 1.0);
	case 11:
		return Color(0.62, 0.18, 0.14, 1.0);
	case 12:
		return Color(0.72, 0.72, 0.68, 1.0);
	case 13:
		return Color(0.82, 0.28, 0.18, 1.0);
	case 14:
		return Color(0.86, 0.45, 0.55, 1.0);
	case 15:
		return Color(0.90, 0.88, 0.82, 1.0);
	case 16:
		return Color(0.45, 0.12, 0.14, 1.0);
	case 17:
		return Color(0.62, 0.68, 0.22, 1.0);
	case 18:
		return Color(0.18, 0.58, 0.32, 1.0);
	case 19:
		return Color(0.12, 0.48, 0.42, 1.0);
	case 20:
		return Color(0.78, 0.42, 0.58, 1.0);
	case 21:
		return Color(0.92, 0.78, 0.28, 1.0);
	case 22:
		return Color(0.48, 0.28, 0.62, 1.0);
	case 23:
		return Color(0.16, 0.32, 0.58, 1.0);
	case 24:
		return Color(0.58, 0.36, 0.18, 1.0);
	default:
		return Color(0.72, 0.16, 0.12, 1.0);
	}
}

void Color::set(scalar r, scalar g, scalar b, scalar a)
{
	m_r = r;
	m_g = g;
	m_b = b;
	m_a = a;
}

void Color::set(scalar r, scalar g, scalar b)
{
	m_r = r;
	m_g = g;
	m_b = b;
	m_a = 1.0;
}

void Color::set(const Color &other)
{
	m_r = other.m_r;
	m_g = other.m_g;
	m_b = other.m_b;
	m_a = other.m_a;
}

void Color::reset()
{
	m_r = 0;
	m_g = 0;
	m_b = 0;
	m_a = 1.0;
}

Color Color::get() const { return *this; }

void Color::get(scalar &ri, scalar &gi, scalar &bi, scalar &ai) const
{
	ri = m_r;
	gi = m_g;
	bi = m_b;
	ai = m_a;
}

void Color::applyCurve(scalar gamma, scalar gain)
{
	// Avoid cancellation when the curve is exactly the identity.
	if (gamma == 1)
		return;
	m_r = pow(m_r + gain, gamma) - gain;
	m_g = pow(m_g + gain, gamma) - gain;
	m_b = pow(m_b + gain, gamma) - gain;
}

Color Color::gained(scalar gain) const
{
	return {m_r * gain, m_g * gain, m_b * gain, m_a * gain};
}

scalar Color::lumma() const
{
	return sqrt(0.299 * m_r * m_r + 0.587 * m_g * m_g + 0.114 * m_b * m_b);
}

void Color::mix(const Color &other, scalar alpha)
{
	m_r = MU::lerp(m_r, other.m_r, alpha);
	m_g = MU::lerp(m_g, other.m_g, alpha);
	m_b = MU::lerp(m_b, other.m_b, alpha);
}

void Color::mixSumm(const Color &other, scalar alpha)
{
	m_r += other.m_r * alpha;
	m_g += other.m_g * alpha;
	m_b += other.m_b * alpha;
}

void Color::add(const Color &other)
{
	m_r += other.m_r;
	m_g += other.m_g;
	m_b += other.m_b;
	m_a += other.m_a;
	m_a = std::min(scalar(1.0), m_a);
}

void Color::blend(const Color &other)
{
	m_r = (m_r + other.m_r) / scalar(2.0);
	m_g = (m_g + other.m_g) / scalar(2.0);
	m_b = (m_b + other.m_b) / scalar(2.0);
	m_a = (m_a + other.m_a) / scalar(2.0);
}

void Color::setToGamma(scalar gamma, scalar offset)
{
	m_r = pow(m_r + offset, gamma) - offset;
	m_g = pow(m_g + offset, gamma) - offset;
	m_b = pow(m_b + offset, gamma) - offset;
	m_a = pow(m_a + offset, gamma) - offset;
}

void Color::gain(scalar gain)
{
	m_r += gain;
	m_g += gain;
	m_b += gain;
	m_a += gain;
}

void Color::saturate(scalar sat)
{
	auto total = m_r + m_g + m_b;
	auto med = total / 3.0;
	m_r = med + (m_r - med) * sat;
	m_g = med + (m_g - med) * sat;
	m_b = med + (m_b - med) * sat;
}

Color Color::dimm(scalar factor) const
{
	return *this / factor;
}

Color &Color::operator*=(const Color &inputColor)
{
	m_r *= inputColor.m_r;
	m_g *= inputColor.m_g;
	m_b *= inputColor.m_b;
	m_a *= inputColor.m_a;

	return *this;
}

Color &Color::operator*=(scalar factor)
{
	m_r *= factor;
	m_g *= factor;
	m_b *= factor;
	m_a *= factor;

	return *this;
}

Color &Color::operator+=(const Color &inputColor)
{
	m_r += inputColor.m_r;
	m_g += inputColor.m_g;
	m_b += inputColor.m_b;
	m_a += inputColor.m_a;

	return *this;
}

Color &Color::operator+=(scalar factor)
{
	m_r += factor;
	m_g += factor;
	m_b += factor;
	m_a += factor;

	return *this;
}

Color &Color::operator-=(const Color &inputColor)
{
	m_r -= inputColor.m_r;
	m_g -= inputColor.m_g;
	m_b -= inputColor.m_b;
	m_a -= inputColor.m_a;

	return *this;
}

Color &Color::operator-=(scalar factor)
{
	m_r -= factor;
	m_g -= factor;
	m_b -= factor;
	m_a -= factor;

	return *this;
}

Color Color::operator/(scalar factor) const
{
	return {m_r / (scalar)factor, m_g / (scalar)factor, m_b / (scalar)factor,
			m_a / (scalar)factor};
}

Color Color::operator/(const Color &inputColor) const
{
	return {m_r / inputColor.m_r, m_g / inputColor.m_g, m_b / inputColor.m_b,
			m_a / inputColor.m_a};
}

Color Color::operator*(const Color &inputColor) const
{
	return {inputColor.m_r * m_r, inputColor.m_g * m_g, inputColor.m_b * m_b,
			inputColor.m_a * m_a};
}

Color Color::operator*(const scalar factor) const
{
	return {factor * m_r, factor * m_g, factor * m_b, factor * m_a};
}

Color Color::operator-(scalar factor) const
{
	return {m_r - factor, m_g - factor, m_b - factor, m_a - factor};
}

Color Color::operator-(const Color &inputColor) const
{
	return {m_r - inputColor.m_r, m_g - inputColor.m_g, m_b - inputColor.m_b,
			m_a - inputColor.m_a};
}

Color Color::operator+(scalar factor) const
{
	return {factor + m_r, factor + m_g, factor + m_b, factor + m_a};
}

Color Color::operator+(const Color &other) const
{
	return {m_r + other.m_r, m_g + other.m_g, m_b + other.m_b, m_a + other.m_a};
}

void Color::toRGBA8888(std::array<unsigned char, 4> &tbuff) const
{
	tbuff[0] = (unsigned char)char(MU::remap(m_r, scalar(255.0)));
	tbuff[1] = (unsigned char)char(MU::remap(m_g, scalar(255.0)));
	tbuff[2] = (unsigned char)char(MU::remap(m_b, scalar(255.0)));
	tbuff[3] = (unsigned char)char(MU::remap(m_a, scalar(255.0)));
}

Color Color::zero{(scalar)0.0, (scalar)0.0, (scalar)0.0, (scalar)1.0};

Color Color::blue(Color(0.55, 0.45, 0.55, 1.0));
Color Color::bluishGreen(Color(0.50, 0.66, 0.55, 1.0));
Color Color::bluegreen(Color(0.66, 0.47, 0.66, 1.0));
Color Color::bluishPurple(Color(0.67, 0.67, 0.67, 1.0));
Color Color::greenishYellow(Color(0.66, 0.50, 0.55, 1.0));
Color Color::green(Color(0.66, 0.66, 0.50, 1.0));
Color Color::greenishBlue(Color(0.50, 0.46, 0.66, 1.0));
Color Color::orangePink(Color(0.46, 0.66, 0.55, 1.0));
Color Color::orange(Color(0.45, 0.66, 0.66, 1.0));
Color Color::pink(Color(0.67, 0.67, 0.67, 1.0));
Color Color::reddishOrange(Color(0.55, 0.66, 0.65, 1.0));
Color Color::red(Color(0.66, 0.66, 0.50, 1.0));
Color Color::reddishPurple(Color(0.55, 0.66, 0.55, 1.0));
Color Color::redPurple(Color(0.66, 0.45, 0.55, 1.0));
Color Color::purple(Color(0.55, 0.66, 0.65, 1.0));
Color Color::purplishBlue(Color(0.55, 0.46, 0.65, 1.0));
Color Color::purplishPink(Color(0.66, 0.66, 0.55, 1.0));
Color Color::purplishRed(Color(0.45, 0.66, 0.55, 1.0));
Color Color::white(Color(0.67, 0.47, 0.47, 1.0));
Color Color::yellowGreen(Color(0.55, 0.66, 0.55, 1.0));
Color Color::yellowishOrange(Color(0.45, 0.66, 0.55, 1.0));
Color Color::yellow(Color(0.66, 0.66, 0.55, 1.0));
Color  Color::yellowishGreen(Color(0.55, 0.66, 0.55, 1.0));
Color           Color::black(Color(0.22, 0.22, 0.22, 1.0));
Color    Color::grey(Color(0.55, 0.55, 0.55, 1.0));
